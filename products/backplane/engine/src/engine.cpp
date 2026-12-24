// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "bn/engine.h"

#include "modules.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/stn.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace bn {

namespace {

constexpr double kTwoPi = hba::dsp::kTwoPi;

// The master filter's output as weights on its input, its band and its low, the band's before the filter's own k, so a
// change of mode fades across one running filter.
constexpr hba::dsp::SvfMix filterOutputs(FilterMode mode) noexcept HBA_NONBLOCKING {
    switch (mode) {
    case FilterMode::lowpass:
        break;
    case FilterMode::bandpass:
        return hba::dsp::SvfMix::bandpass(1.0);
    case FilterMode::highpass:
        return hba::dsp::SvfMix::highpass(1.0);
    case FilterMode::notch:
        return hba::dsp::SvfMix::notch(1.0);
    }
    return hba::dsp::SvfMix::lowpass();
}

// One step of a fade that arrives, so what it settles on is exactly its target.
double fadeStep(double value, double target, double coef) noexcept HBA_NONBLOCKING {
    const double next = value + coef * (target - value);
    return std::abs(target - next) < 1.0e-5 ? target : next;
}

hba::dsp::SvfMix fadeStep(const hba::dsp::SvfMix& value, const hba::dsp::SvfMix& target,
                          double coef) noexcept HBA_NONBLOCKING {
    return {fadeStep(value.m0, target.m0, coef), fadeStep(value.m1, target.m1, coef),
            fadeStep(value.m2, target.m2, coef)};
}

// What a split makes of a sample: three lanes, and the dry sound in phase with their sum.
struct SplitLanes {
    std::array<double, kLaneCount> left{}, right{};
    double dryL = 0.0, dryR = 0.0;
};

// Exact-Reconstruction 3-Way Fuzzy STN Splitter (JAES 2023)
// 1 forward stereo FFT + 9x9 horizontal/vertical median + raised-cosine fuzzy soft masks
// (mS + mT + mN == 1.000000 identically on every bin) + 3 inverse stereo FFTs with 4x Hann^2 COLA.
// Exact end-to-end latency == fftSize samples. Zero allocation, [[clang::nonblocking]].
class StnSplitter {
  public:
    static constexpr int kMaxN = kMaxStftSize;
    static constexpr int kMaxBins = kMaxN / 2 + 1;
    static constexpr int kHistFrames = 9;

    void prepare(int fftSize, double sampleRate) noexcept HBA_NONBLOCKING {
        sr_ = std::max(sampleRate, 8000.0);
        fft_.prepare(fftSize);
        size_ = fft_.size();
        hop_ = size_ / 4;
        mask_ = size_ - 1;
        numBins_ = fft_.numBins();

        const double invN = 1.0 / static_cast<double>(size_);
        for (int i = 0; i < size_; ++i) {
            const float w = static_cast<float>(0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(i) * invN)));
            anaWin_[static_cast<std::size_t>(i)] = w;
            synWin_[static_cast<std::size_t>(i)] = w * (2.0f / 3.0f);
        }

        // Precompute log-spaced bin ranges for 64-bin live workbench spectrum analyzer.
        const double minHz = law::kSpectrumLowHz;
        const double ratio = law::spectrumHighHz(sr_) / minHz;
        const double hzPerBin = sr_ / static_cast<double>(size_);
        for (int b = 0; b < kSpectrumBins; ++b) {
            const double f0 = minHz * std::pow(ratio, static_cast<double>(b) / static_cast<double>(kSpectrumBins));
            const double f1 = minHz * std::pow(ratio, static_cast<double>(b + 1) / static_cast<double>(kSpectrumBins));
            const int k0 = std::clamp(static_cast<int>(std::floor(f0 / hzPerBin)), 1, numBins_ - 1);
            const int k1 = std::clamp(static_cast<int>(std::ceil(f1 / hzPerBin)), k0, numBins_ - 1);
            specBinStart_[static_cast<std::size_t>(b)] = k0;
            specBinEnd_[static_cast<std::size_t>(b)] = k1;
            specBinHz_[static_cast<std::size_t>(b)] = std::sqrt(f0 * f1);
        }
        cachedThreeBandLowHz_ = -1.0;
        cachedThreeBandHighHz_ = -1.0;
        cachedMsLowHz_ = -1.0;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        const auto clear = [](auto& line, int count) noexcept HBA_NONBLOCKING {
            for (int i = 0; i < count; ++i)
                line[static_cast<std::size_t>(i)] = 0.0f;
        };
        clear(inL_, size_);
        clear(inR_, size_);
        for (auto& line : outL_)
            clear(line, size_);
        for (auto& line : outR_)
            clear(line, size_);
        for (auto& frame : magHist_)
            clear(frame, numBins_);
        clear(prevMag_, numBins_);
        for (auto& x : specA_)
            x = 0.0f;
        for (auto& x : specB_)
            x = 0.0f;
        for (auto& x : specC_)
            x = 0.0f;
        pos_ = 0;
        hopCounter_ = 0;
        histIdx_ = 0;
        centroid_ = 0.0f;
        flux_ = 0.0f;
    }

    int fftSize() const noexcept HBA_NONBLOCKING { return size_; }

    // Processes one stereo sample. When `runStnSynthesis` is true, fills laneA/B/C with exact
    // 3-way fuzzy STN outputs summing to delayed input (< -110 dB). When false, skips the 3 IFFTs
    // and only updates the live analyzer spectrum + centroid/flux weighted by active split mode.
    void processSample(float inL, float inR, bool runStnSynthesis, SplitMode mode, float focus01, double splitLowHz,
                       double splitHighHz, float& aL, float& aR, float& bL, float& bR, float& cL,
                       float& cR) noexcept HBA_NONBLOCKING {
        const auto p = static_cast<std::size_t>(pos_);
        if (runStnSynthesis) {
            aL = outL_[0][p];
            aR = outR_[0][p];
            bL = outL_[1][p];
            bR = outR_[1][p];
            cL = outL_[2][p];
            cR = outR_[2][p];
        } else {
            aL = aR = bL = bR = cL = cR = 0.0f;
        }
        for (int lane = 0; lane < kLaneCount; ++lane) {
            outL_[static_cast<std::size_t>(lane)][p] = 0.0f;
            outR_[static_cast<std::size_t>(lane)][p] = 0.0f;
        }

        inL_[p] = std::isfinite(inL) ? inL : 0.0f;
        inR_[p] = std::isfinite(inR) ? inR : 0.0f;

        pos_ = (pos_ + 1) & mask_;
        ++hopCounter_;

        if (hopCounter_ < hop_)
            return;
        hopCounter_ = 0;

        const auto analyse = [&](int first, int last, int offset) noexcept HBA_NONBLOCKING {
            for (int i = first; i < last; ++i) {
                const auto idx = static_cast<std::size_t>(i + offset);
                const auto j = static_cast<std::size_t>(i);
                timeL_[j] = inL_[idx] * anaWin_[j];
                timeR_[j] = inR_[idx] * anaWin_[j];
            }
        };
        analyse(0, size_ - pos_, pos_);
        analyse(size_ - pos_, size_, pos_ - size_);

        fft_.forwardStereo(timeL_.data(), timeR_.data(), reL_.data(), imL_.data(), reR_.data(), imR_.data(),
                           scratchRe_.data(), scratchIm_.data());

        auto& curMag = magHist_[static_cast<std::size_t>(histIdx_)];
        double magSum = 0.0;
        double weightedBin = 0.0;
        double fluxSum = 0.0;
        for (int k = 0; k < numBins_; ++k) {
            const auto idx = static_cast<std::size_t>(k);
            const float pL = reL_[idx] * reL_[idx] + imL_[idx] * imL_[idx];
            const float pR = reR_[idx] * reR_[idx] + imR_[idx] * imR_[idx];
            const float m = std::sqrt(0.5f * (pL + pR));
            curMag[idx] = m;
            if (k >= 1) {
                magSum += static_cast<double>(m);
                weightedBin += static_cast<double>(k) * static_cast<double>(m);
                const float diff = m - prevMag_[idx];
                if (diff > 0.0f)
                    fluxSum += static_cast<double>(diff);
            }
            prevMag_[idx] = m;
        }
        if (magSum > 1.0e-7) {
            const double centBin = weightedBin / magSum;
            const double centHz = std::max(20.0, centBin * sr_ / static_cast<double>(size_));
            const double norm = (std::log2(centHz) - std::log2(40.0)) / (std::log2(16000.0) - std::log2(40.0));
            const float targetC = static_cast<float>(std::clamp(norm, 0.0, 1.0));
            const float targetF = static_cast<float>(std::clamp(fluxSum / (magSum + 1.0e-5) * 1.4, 0.0, 1.0));
            centroid_ += 0.35f * (targetC - centroid_);
            flux_ += 0.45f * (targetF - flux_);
        } else {
            centroid_ *= 0.85f;
            flux_ *= 0.75f;
        }

        if (runStnSynthesis) {
            hba::dsp::stnMedians(magHist_, curMag, numBins_, scratchRe_, maskA_, maskB_);
            // Clang can vectorize this loop by evaluating cosines even outside the transition bands.
            // Preserve the early exits in the mask law. The median passes still vectorize.
#if defined(__clang__)
#pragma clang loop vectorize(disable)
#endif
            for (int k = 0; k < numBins_; ++k) {
                const auto idx = static_cast<std::size_t>(k);
                const auto masks = law::stnFuzzyMasks(maskA_[idx], maskB_[idx], focus01);
                maskA_[idx] = masks[0];
                maskB_[idx] = masks[1];
                maskC_[idx] = masks[2];
            }

            const std::array laneMasks{maskA_.data(), maskB_.data(), maskC_.data()};
            for (std::size_t lu = 0; lu < laneMasks.size(); ++lu) {
                for (int k = 0; k < numBins_; ++k) {
                    const auto idx = static_cast<std::size_t>(k);
                    const float gain = laneMasks[lu][idx];
                    laneReL_[idx] = reL_[idx] * gain;
                    laneImL_[idx] = imL_[idx] * gain;
                    laneReR_[idx] = reR_[idx] * gain;
                    laneImR_[idx] = imR_[idx] * gain;
                }
                fft_.inverseStereo(laneReL_.data(), laneImL_.data(), laneReR_.data(), laneImR_.data(), timeL_.data(),
                                   timeR_.data());
                const auto overlap = [&](int first, int last, int offset) noexcept HBA_NONBLOCKING {
                    for (int i = first; i < last; ++i) {
                        const auto idx = static_cast<std::size_t>(i + offset);
                        const auto j = static_cast<std::size_t>(i);
                        outL_[lu][idx] += timeL_[j] * synWin_[j];
                        outR_[lu][idx] += timeR_[j] * synWin_[j];
                    }
                };
                overlap(0, size_ - pos_, pos_);
                overlap(size_ - pos_, size_, pos_ - size_);
            }
        }

        if (mode == SplitMode::threeBand && (std::abs(splitLowHz - cachedThreeBandLowHz_) > 1.0e-6 ||
                                             std::abs(splitHighHz - cachedThreeBandHighHz_) > 1.0e-6)) {
            for (int b = 0; b < kSpectrumBins; ++b) {
                const auto bu = static_cast<std::size_t>(b);
                const auto resp = law::threeBandResponses(specBinHz_[bu], splitLowHz, splitHighHz, sr_);
                const float mA = static_cast<float>(std::abs(resp[0]));
                const float mB = static_cast<float>(std::abs(resp[1]));
                const float mC = static_cast<float>(std::abs(resp[2]));
                const float s = std::max(mA + mB + mC, 1.0e-5f);
                cachedThreeBandWA_[bu] = mA / s;
                cachedThreeBandWB_[bu] = mB / s;
                cachedThreeBandWC_[bu] = mC / s;
            }
            cachedThreeBandLowHz_ = splitLowHz;
            cachedThreeBandHighHz_ = splitHighHz;
        } else if (mode == SplitMode::msSub && std::abs(splitLowHz - cachedMsLowHz_) > 1.0e-6) {
            const double clampedLo = law::clampSplitLowHz(splitLowHz, sr_);
            for (int b = 0; b < kSpectrumBins; ++b) {
                const auto bu = static_cast<std::size_t>(b);
                cachedMsWA_[bu] = static_cast<float>(std::abs(law::lr4Lp(specBinHz_[bu], clampedLo, sr_)));
            }
            cachedMsLowHz_ = splitLowHz;
        }

        const float invNorm = 4.0f / static_cast<float>(size_);
        for (int b = 0; b < kSpectrumBins; ++b) {
            const auto bu = static_cast<std::size_t>(b);
            const int k0 = specBinStart_[bu];
            const int k1 = specBinEnd_[bu];
            float sumA = 0.0f;
            float sumB = 0.0f;
            float sumC = 0.0f;
            const int span = std::max(1, k1 - k0 + 1);

            float wA = 1.0f / 3.0f;
            float wB = 1.0f / 3.0f;
            float wC = 1.0f / 3.0f;
            if (mode == SplitMode::threeBand) {
                wA = cachedThreeBandWA_[bu];
                wB = cachedThreeBandWB_[bu];
                wC = cachedThreeBandWC_[bu];
            } else if (mode == SplitMode::msSub) {
                const float lp = cachedMsWA_[bu];
                const float hp = 1.0f - lp;
                wA = lp;
                wB = hp * 0.5f;
                wC = hp * 0.5f;
            }

            for (int k = k0; k <= k1; ++k) {
                const auto ku = static_cast<std::size_t>(k);
                const float mag = curMag[ku] * invNorm;
                if (runStnSynthesis) {
                    sumA += mag * maskA_[ku];
                    sumB += mag * maskB_[ku];
                    sumC += mag * maskC_[ku];
                } else if (mode == SplitMode::msSub) {
                    const float mRe = 0.5f * (reL_[ku] + reR_[ku]);
                    const float mIm = 0.5f * (imL_[ku] + imR_[ku]);
                    const float sRe = 0.5f * (reL_[ku] - reR_[ku]);
                    const float sIm = 0.5f * (imL_[ku] - imR_[ku]);
                    const float mMag = std::sqrt(mRe * mRe + mIm * mIm) * invNorm;
                    const float sMag = std::sqrt(sRe * sRe + sIm * sIm) * invNorm;
                    sumA += mag * wA;
                    sumB += mMag * (1.0f - wA);
                    sumC += sMag * (1.0f - wA);
                } else {
                    sumA += mag * wA;
                    sumB += mag * wB;
                    sumC += mag * wC;
                }
            }
            const float invSpan = 1.0f / static_cast<float>(span);
            const float barA = law::spectrumUnit(sumA * invSpan);
            const float barB = law::spectrumUnit(sumB * invSpan);
            const float barC = law::spectrumUnit(sumC * invSpan);
            specA_[bu] = 0.62f * specA_[bu] + 0.38f * barA;
            specB_[bu] = 0.62f * specB_[bu] + 0.38f * barB;
            specC_[bu] = 0.62f * specC_[bu] + 0.38f * barC;
        }

        histIdx_ = (histIdx_ + 1) % kHistFrames;
    }

    const std::array<float, kSpectrumBins>& specA() const noexcept HBA_NONBLOCKING { return specA_; }
    const std::array<float, kSpectrumBins>& specB() const noexcept HBA_NONBLOCKING { return specB_; }
    const std::array<float, kSpectrumBins>& specC() const noexcept HBA_NONBLOCKING { return specC_; }
    float centroid() const noexcept HBA_NONBLOCKING { return centroid_; }
    float flux() const noexcept HBA_NONBLOCKING { return flux_; }

  private:
    hba::dsp::RealFft<kMaxN> fft_{};
    double sr_ = 48000.0;
    int size_ = 2048;
    int hop_ = 512;
    int mask_ = 2047;
    int numBins_ = 1025;
    int pos_ = 0;
    int hopCounter_ = 0;
    int histIdx_ = 0;

    std::array<float, kMaxN> anaWin_{};
    std::array<float, kMaxN> synWin_{};
    std::array<float, kMaxN> inL_{};
    std::array<float, kMaxN> inR_{};
    std::array<std::array<float, kMaxN>, kLaneCount> outL_{};
    std::array<std::array<float, kMaxN>, kLaneCount> outR_{};

    std::array<float, kMaxN> timeL_{};
    std::array<float, kMaxN> timeR_{};
    std::array<float, kMaxN> scratchRe_{};
    std::array<float, kMaxN> scratchIm_{};

    std::array<float, kMaxBins> reL_{};
    std::array<float, kMaxBins> imL_{};
    std::array<float, kMaxBins> reR_{};
    std::array<float, kMaxBins> imR_{};

    std::array<float, kMaxBins> laneReL_{};
    std::array<float, kMaxBins> laneImL_{};
    std::array<float, kMaxBins> laneReR_{};
    std::array<float, kMaxBins> laneImR_{};

    std::array<std::array<float, kMaxBins>, kHistFrames> magHist_{};
    std::array<float, kMaxBins> prevMag_{};
    std::array<float, kMaxBins> maskA_{};
    std::array<float, kMaxBins> maskB_{};
    std::array<float, kMaxBins> maskC_{};

    std::array<int, kSpectrumBins> specBinStart_{};
    std::array<int, kSpectrumBins> specBinEnd_{};
    std::array<double, kSpectrumBins> specBinHz_{};
    std::array<float, kSpectrumBins> specA_{};
    std::array<float, kSpectrumBins> specB_{};
    std::array<float, kSpectrumBins> specC_{};
    double cachedThreeBandLowHz_ = -1.0;
    double cachedThreeBandHighHz_ = -1.0;
    std::array<float, kSpectrumBins> cachedThreeBandWA_{};
    std::array<float, kSpectrumBins> cachedThreeBandWB_{};
    std::array<float, kSpectrumBins> cachedThreeBandWC_{};
    double cachedMsLowHz_ = -1.0;
    std::array<float, kSpectrumBins> cachedMsWA_{};
    float centroid_ = 0.0f;
    float flux_ = 0.0f;
};

// Built-in deterministic studio audition synth (zero-alloc, real-time safe).
struct AuditionSynth {
    double sampleRate = 48000.0;
    double phase1 = 0.0;
    double phase2 = 0.0;
    double phase3 = 0.0;
    double subPhase = 0.0;
    std::array<double, 4> chordPhases{};
    std::uint32_t rng = 0x13579bdfu;
    hba::dsp::SvfState lpL{}, lpR{};
    hba::dsp::SvfState hatHp{};

    void prepare(double sr) noexcept HBA_NONBLOCKING {
        sampleRate = std::max(sr, 8000.0);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        phase1 = phase2 = phase3 = subPhase = 0.0;
        for (auto& x : chordPhases)
            x = 0.0;
        rng = 0x13579bdfu;
        lpL.reset();
        lpR.reset();
        hatHp.reset();
    }

    double nextNoise() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<double>(static_cast<std::int32_t>(rng)) * (1.0 / 2147483648.0);
    }

    void processSample(AuditionLoop loop, double barBeat, double bpm, float& outL,
                       float& outR) noexcept HBA_NONBLOCKING {
        outL = outR = 0.0f;
        if (loop == AuditionLoop::off)
            return;
        const double dt = 1.0 / sampleRate;
        const double beatIn2Bars = std::fmod(std::max(0.0, barBeat), 8.0);
        const double beatInBar = std::fmod(beatIn2Bars, 4.0);
        const double secPerBeat = 60.0 / std::clamp(bpm, kMinBpm, kMaxBpm);

        switch (loop) {
        case AuditionLoop::neuroBass: {
            constexpr std::array<double, 4> kNotes{29.0, 32.0, 31.0, 24.0};
            const int step = std::clamp(static_cast<int>(beatIn2Bars * 0.5), 0, 3);
            const double f0 = hba::dsp::midiToHz(kNotes[static_cast<std::size_t>(step)]);
            phase1 += f0 * 0.994 * dt;
            phase2 += f0 * 1.006 * dt;
            phase3 += f0 * 2.003 * dt;
            subPhase += f0 * dt;
            phase1 -= std::floor(phase1);
            phase2 -= std::floor(phase2);
            phase3 -= std::floor(phase3);
            subPhase -= std::floor(subPhase);

            const double saw1 = 2.0 * phase1 - 1.0;
            const double saw2 = 2.0 * phase2 - 1.0;
            const double saw3 = 2.0 * phase3 - 1.0;
            const double sub = std::sin(kTwoPi * subPhase);
            const double lfo = 0.5 + 0.5 * std::sin(kTwoPi * beatIn2Bars * 0.25);
            const double cut = 260.0 + 1850.0 * lfo * lfo;
            const auto c = hba::dsp::SvfCoefs::make(cut, 2.1, sampleRate);
            const double rawL = std::tanh(1.6 * (0.55 * saw1 + 0.45 * saw2 + 0.35 * saw3));
            const double rawR = std::tanh(1.6 * (0.45 * saw1 + 0.55 * saw2 - 0.35 * saw3));
            outL = static_cast<float>(0.34 * sub + 0.38 * lpL.lowpass(c, rawL));
            outR = static_cast<float>(0.34 * sub + 0.38 * lpR.lowpass(c, rawR));
            break;
        }
        case AuditionLoop::drumBreak: {
            const double stepF = beatInBar * 4.0;
            const int step = std::clamp(static_cast<int>(std::floor(stepF)), 0, 15);
            const double stepAge = (stepF - static_cast<double>(step)) * (secPerBeat * 0.25);
            double sigL = 0.0;
            double sigR = 0.0;
            if (step == 0 || step == 10) {
                const double env = std::exp(-stepAge / 0.095);
                const double fKick = 52.0 + 190.0 * std::exp(-stepAge / 0.014);
                subPhase += fKick * dt;
                subPhase -= std::floor(subPhase);
                const double kSig = std::tanh(1.8 * env * std::sin(kTwoPi * subPhase));
                sigL += 0.62 * kSig;
                sigR += 0.62 * kSig;
            }
            const bool mainSnare = (step == 4 || step == 12);
            const bool ghostSnare = (step == 7 || step == 9 || step == 15);
            if (mainSnare || ghostSnare) {
                const double gain = mainSnare ? 0.52 : 0.20;
                const double bodyEnv = std::exp(-stepAge / (mainSnare ? 0.065 : 0.032));
                const double wireEnv = std::exp(-stepAge / (mainSnare ? 0.110 : 0.045));
                phase1 += (185.0 + 110.0 * std::exp(-stepAge / 0.009)) * dt;
                phase1 -= std::floor(phase1);
                const double body = bodyEnv * std::sin(kTwoPi * phase1);
                const auto c = hba::dsp::SvfCoefs::make(mainSnare ? 2600.0 : 3400.0, 0.9, sampleRate);
                const double wireL = wireEnv * lpL.highpass(c, nextNoise());
                const double wireR = wireEnv * lpR.highpass(c, nextNoise());
                sigL += gain * (0.65 * body + 0.72 * wireL);
                sigR += gain * (0.65 * body + 0.72 * wireR);
            }
            {
                const double hatGain = (step % 2 == 0) ? 0.20 : 0.10;
                const double hatEnv = std::exp(-stepAge / ((step == 2 || step == 14) ? 0.060 : 0.022));
                const auto hc = hba::dsp::SvfCoefs::make(7800.0, 1.1, sampleRate);
                const double h = hatGain * hatEnv * hatHp.highpass(hc, nextNoise());
                const double pan = (step & 1) ? 0.22 : -0.22;
                sigL += h * (1.0 - pan);
                sigR += h * (1.0 + pan);
            }
            outL = static_cast<float>(sigL);
            outR = static_cast<float>(sigR);
            break;
        }
        case AuditionLoop::choirPad: {
            constexpr std::array<std::array<double, 4>, 2> kChords{{
                {53.0, 60.0, 63.0, 67.0},
                {49.0, 56.0, 60.0, 63.0},
            }};
            const auto& notes = kChords[beatIn2Bars < 4.0 ? 0u : 1u];
            double sL = 0.0;
            double sR = 0.0;
            for (int v = 0; v < 4; ++v) {
                const double f = hba::dsp::midiToHz(notes[static_cast<std::size_t>(v)]);
                const double vib = 1.0 + 0.0025 * std::sin(kTwoPi * (beatIn2Bars * 0.5 + 0.21 * v));
                chordPhases[static_cast<std::size_t>(v)] += f * vib * dt;
                chordPhases[static_cast<std::size_t>(v)] -= std::floor(chordPhases[static_cast<std::size_t>(v)]);
                const double p = chordPhases[static_cast<std::size_t>(v)];
                const double voice =
                    0.55 * std::sin(kTwoPi * p) + 0.30 * std::sin(2.0 * kTwoPi * p) + 0.15 * std::sin(3.0 * kTwoPi * p);
                const double pan = -0.55 + 0.36 * static_cast<double>(v);
                sL += voice * (0.5 - 0.35 * pan);
                sR += voice * (0.5 + 0.35 * pan);
            }
            const auto c =
                hba::dsp::SvfCoefs::make(2400.0 + 1200.0 * std::sin(kTwoPi * beatIn2Bars * 0.125), 0.9, sampleRate);
            outL = static_cast<float>(0.38 * lpL.lowpass(c, sL));
            outR = static_cast<float>(0.38 * lpR.lowpass(c, sR));
            break;
        }
        case AuditionLoop::pluckArp: {
            constexpr std::array<double, 8> kArp{53.0, 60.0, 63.0, 67.0, 70.0, 67.0, 63.0, 56.0};
            const double stepF = beatInBar * 4.0;
            const int step = std::clamp(static_cast<int>(std::floor(stepF)), 0, 15);
            const double age = (stepF - static_cast<double>(step)) * (secPerBeat * 0.25);
            const double f = hba::dsp::midiToHz(kArp[static_cast<std::size_t>(step % 8)]);
            phase1 += f * dt;
            phase2 += f * 1.004 * dt;
            phase1 -= std::floor(phase1);
            phase2 -= std::floor(phase2);
            const double ampEnv = std::exp(-age / 0.085);
            const double cutEnv = 520.0 + 4800.0 * std::exp(-age / 0.032);
            const auto c = hba::dsp::SvfCoefs::make(cutEnv, 1.8, sampleRate);
            const double rawL = (2.0 * phase1 - 1.0) * ampEnv;
            const double rawR = (2.0 * phase2 - 1.0) * ampEnv;
            outL = static_cast<float>(0.45 * lpL.lowpass(c, rawL));
            outR = static_cast<float>(0.45 * lpR.lowpass(c, rawR));
            break;
        }
        case AuditionLoop::off:
            break;
        }
    }
};

} // namespace

struct Engine::Impl {
    double sr = 48000.0;
    int stftSize = 2048;
    int osFactor = 2;

    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves modCurves = defaultModCurves();
    hba::core::ModPlayback<Motion> modPlayback{};
    MapCurve lutCurve = defaultLutCurve();
    LutAdaa2Table lutTable{};
    std::uint64_t lutVersion = 1;

    StnSplitter stn{};
    hba::dsp::ThreeBandSplit threeBandL{};
    hba::dsp::ThreeBandSplit threeBandR{};
    hba::dsp::Lr4Split msSplitL{};
    hba::dsp::Lr4Split msSplitR{};

    // Constant-latency input delay line (size == stftSize) for exact alignment across all 4 split modes.
    std::array<double, StnSplitter::kMaxN> inDelayL{};
    std::array<double, StnSplitter::kMaxN> inDelayR{};
    int inDelayPos = 0;

    // Matched HIIR oversamplers for all 3 lanes + dry aligner (both 2x and 4x pre-prepared for nonblocking switch).
    std::array<hba::dsp::Oversampler, kLaneCount> laneOs2L{};
    std::array<hba::dsp::Oversampler, kLaneCount> laneOs2R{};
    std::array<hba::dsp::Oversampler, kLaneCount> laneOs4L{};
    std::array<hba::dsp::Oversampler, kLaneCount> laneOs4R{};
    hba::dsp::Oversampler dryOs2L{};
    hba::dsp::Oversampler dryOs2R{};
    hba::dsp::Oversampler dryOs4L{};
    hba::dsp::Oversampler dryOs4R{};

    // 3 lanes x 2 serial modular slots (prepared for 1x, 2x, 4x rates).
    std::array<std::array<dsp::ModuleSlot, kSlotsPerLane>, kLaneCount> slots{};

    std::array<double, kLaneCount> fbL{};
    std::array<double, kLaneCount> fbR{};
    std::array<hba::dsp::DcBlocker, kLaneCount> fbDcL{};
    std::array<hba::dsp::DcBlocker, kLaneCount> fbDcR{};

    std::array<double, kLaneCount> laneEnv{};
    double sideEnv = 0.0;
    std::array<double, kLaneCount> laneLevelSmooth{};
    std::array<double, kLaneCount> laneMuteGain{1.0, 1.0, 1.0};

    // Master chain: Post SVF -> Bilinear Tilt -> LR4 Sub Shield -> Limiter.
    hba::dsp::SvfState postSvfL{};
    hba::dsp::SvfState postSvfR{};
    law::TiltState tiltL{};
    law::TiltState tiltR{};
    hba::dsp::Lr4Split subShieldL{};
    hba::dsp::Lr4Split subShieldR{};
    hba::dsp::Lr4Allpass drySubApL{};
    hba::dsp::Lr4Allpass drySubApR{};
    hba::dsp::Limiter limiter{};

    // Parameter smoothers (per-sample one-pole).
    double smMix = 1.0;
    double smOutGain = 1.0;
    double smBusFb = 0.0;
    double smFilterHz = 16000.0;
    double smFilterRes = 0.10;
    double smTiltDb = 0.0;
    double smWidth = 1.0;
    double smSplitLowHz = 180.0;
    double smSplitHighHz = 2400.0;
    double smSubSplit = 95.0;
    double smPerfX = 0.0;
    double smPerfY = 0.0;
    double smCurveDrive = 0.45;
    std::array<double, kLaneCount> smLaneGain{1.0, 1.0, 1.0};
    std::array<double, kLaneCount> smLaneWidth{0.95, 1.0, 1.25};
    std::array<std::array<double, kSlotsPerLane>, kLaneCount> smSlotAmt{};
    std::array<std::array<double, kSlotsPerLane>, kLaneCount> smSlotTone{};
    std::array<std::array<double, kSlotsPerLane>, kLaneCount> smSlotChar{};
    std::array<double, kModCount> prevModSend{};

    // Split Mode, Filter Mode and Sub Shield fade from what they played to what they play.
    SplitMode activeSplit = SplitMode::stn;
    SplitMode outgoingSplit = SplitMode::stn;
    double splitFade = 1.0;
    int splitWait = 0;
    hba::dsp::SvfMix filterMix{};
    double shieldMix = 1.0;

    double freeSec = 0.0;
    double internalBeat = 0.0;
    double noteAgeSec = 0.0;
    double noteAgeBeats = 0.0;
    double releasePpq = -1.0;
    std::uint32_t noteSeed = 0;
    bool prevGate = false;

    AuditionSynth audition{};
    EngineTelemetry telemetry{};

    double cachedSplitLowHz = -1.0;
    hba::dsp::SvfCoefs cachedSplitLowC{};
    double cachedSplitHighHz = -1.0;
    hba::dsp::SvfCoefs cachedSplitHighC{};
    double cachedPostHz = -1.0;
    double cachedPostRes = -1.0;
    hba::dsp::SvfCoefs cachedPostC{};
    double cachedTiltDb = -1.0e9;
    law::TiltCoefs cachedTiltC{};
    double cachedSubHz = -1.0;
    hba::dsp::SvfCoefs cachedSubC{};

    void prepareSlotsForCurrentRate() noexcept HBA_NONBLOCKING {
        const double osRate = sr * static_cast<double>(osFactor);
        for (int lane = 0; lane < kLaneCount; ++lane) {
            for (int slot = 0; slot < kSlotsPerLane; ++slot)
                slots[static_cast<std::size_t>(lane)][static_cast<std::size_t>(slot)].prepare(osRate);
        }
    }

    void prepare(double sampleRate) {
        sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 48000.0;
        stftSize = stftSizeFor(params, sr);
        osFactor = oversampleFactorFor(params);

        stn.prepare(stftSize, sr);
        for (int i = 0; i < kLaneCount; ++i) {
            const auto lu = static_cast<std::size_t>(i);
            laneOs2L[lu].prepare(2);
            laneOs2R[lu].prepare(2);
            laneOs4L[lu].prepare(4);
            laneOs4R[lu].prepare(4);
            fbDcL[lu].prepare(24.0, sr);
            fbDcR[lu].prepare(24.0, sr);
        }
        dryOs2L.prepare(2);
        dryOs2R.prepare(2);
        dryOs4L.prepare(4);
        dryOs4R.prepare(4);

        prepareSlotsForCurrentRate();
        limiter.prepare(sr);
        audition.prepare(sr);
        lutTable.build(lutCurve);
        cachedSplitLowHz = -1.0;
        cachedSplitHighHz = -1.0;
        cachedPostHz = -1.0;
        cachedPostRes = -1.0;
        cachedTiltDb = -1.0e9;
        cachedSubHz = -1.0;
        reset();
    }

    void resetSubShield() noexcept HBA_NONBLOCKING {
        subShieldL.reset();
        subShieldR.reset();
        drySubApL.reset();
        drySubApR.reset();
    }

    // The outgoing split plays on until the fade is done, so at most two ever run and a further change waits.
    void startSplit(SplitMode mode) noexcept HBA_NONBLOCKING {
        outgoingSplit = activeSplit;
        activeSplit = mode;
        splitFade = 0.0;
        // The STN lanes are whole once every frame that overlaps in them has been made since they began.
        splitWait = mode == SplitMode::stn ? stftSize : 0;
        if (mode == SplitMode::threeBand) {
            threeBandL.reset();
            threeBandR.reset();
        } else if (mode == SplitMode::msSub) {
            msSplitL.reset();
            msSplitR.reset();
        }
    }
    bool playsStn() const noexcept HBA_NONBLOCKING {
        return activeSplit == SplitMode::stn || (splitFade < 1.0 && outgoingSplit == SplitMode::stn);
    }

    // What the lanes hold of their input: the split, delays, modules, oversamplers, feedback, filters and limiter.
    void clearAudio() noexcept HBA_NONBLOCKING {
        stn.reset();
        threeBandL.reset();
        threeBandR.reset();
        msSplitL.reset();
        msSplitR.reset();
        for (int i = 0; i < stftSize; ++i)
            inDelayL[static_cast<std::size_t>(i)] = inDelayR[static_cast<std::size_t>(i)] = 0.0;
        inDelayPos = 0;
        const bool anySolo =
            params.on(ParamId::laneASolo) || params.on(ParamId::laneBSolo) || params.on(ParamId::laneCSolo);
        for (int i = 0; i < kLaneCount; ++i) {
            const auto lu = static_cast<std::size_t>(i);
            laneOs2L[lu].reset();
            laneOs2R[lu].reset();
            laneOs4L[lu].reset();
            laneOs4R[lu].reset();
            fbL[lu] = fbR[lu] = 0.0;
            fbDcL[lu].reset();
            fbDcR[lu].reset();
            laneEnv[lu] = 0.0;
            laneLevelSmooth[lu] = 0.0;
            const bool muted = params.on(laneMuteParam(i));
            const bool soloed = params.on(laneSoloParam(i));
            const bool audible = anySolo ? (soloed && !muted) : !muted;
            laneMuteGain[lu] = audible ? 1.0 : 0.0;
            for (int s = 0; s < kSlotsPerLane; ++s)
                slots[lu][static_cast<std::size_t>(s)].resetTo(
                    static_cast<ModuleKind>(params.choice(laneModParam(i, s))));
        }
        dryOs2L.reset();
        dryOs2R.reset();
        dryOs4L.reset();
        dryOs4R.reset();
        postSvfL.reset();
        postSvfR.reset();
        tiltL.reset();
        tiltR.reset();
        resetSubShield();
        activeSplit = outgoingSplit = static_cast<SplitMode>(params.choice(ParamId::splitMode));
        splitFade = 1.0;
        splitWait = 0;
        filterMix = filterOutputs(static_cast<FilterMode>(params.choice(ParamId::filterMode)));
        shieldMix = params.on(ParamId::subShield) ? 1.0 : 0.0;
        limiter.reset();
        audition.reset();
        sideEnv = 0.0;
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        smMix = static_cast<double>(params[ParamId::mix]);
        smOutGain = hba::dsp::dbToGain(static_cast<double>(params[ParamId::outputGain]));
        smBusFb = static_cast<double>(params[ParamId::busFeedback]);
        smFilterHz = law::clampFilterHz(static_cast<double>(params[ParamId::filterHz]), sr);
        smFilterRes = static_cast<double>(params[ParamId::filterRes]);
        smTiltDb = static_cast<double>(params[ParamId::toneTilt]);
        smWidth = static_cast<double>(params[ParamId::width]);
        smSplitLowHz = law::clampSplitLowHz(static_cast<double>(params[ParamId::splitLowHz]), sr);
        smSplitHighHz = law::clampSplitHighHz(smSplitLowHz, static_cast<double>(params[ParamId::splitHighHz]), sr);
        smSubSplit = law::clampSubSplitHz(static_cast<double>(params[ParamId::subSplit]), sr);
        smPerfX = static_cast<double>(params[ParamId::perfX]);
        smPerfY = static_cast<double>(params[ParamId::perfY]);
        smCurveDrive = static_cast<double>(params[ParamId::curveDrive]);
        for (int i = 0; i < kLaneCount; ++i) {
            const auto lu = static_cast<std::size_t>(i);
            smLaneGain[lu] = hba::dsp::dbToGain(static_cast<double>(params[laneGainParam(i)]));
            smLaneWidth[lu] = static_cast<double>(params[laneWidthParam(i)]);
            for (int s = 0; s < kSlotsPerLane; ++s) {
                const auto su = static_cast<std::size_t>(s);
                smSlotAmt[lu][su] =
                    std::clamp(static_cast<double>(params[laneAmtParam(i, s)]) + 0.30 * smPerfY, 0.0, 1.0);
                smSlotTone[lu][su] =
                    std::clamp(static_cast<double>(params[laneToneParam(i, s)]) + 0.35 * smPerfX, 0.0, 1.0);
                smSlotChar[lu][su] =
                    std::clamp(static_cast<double>(params[laneCharParam(i, s)]) + 0.25 * smPerfY, 0.0, 1.0);
            }
        }
        for (auto& x : prevModSend)
            x = 0.0;
        freeSec = 0.0;
        modPlayback = {};
        internalBeat = 0.0;
        noteAgeSec = 0.0;
        noteAgeBeats = 0.0;
        releasePpq = -1.0;
        noteSeed = 0;
        prevGate = false;
        telemetry = {};
    }

    int latency() const noexcept HBA_NONBLOCKING {
        int osLat = 0;
        if (osFactor == 2)
            osLat = dryOs2L.latencySamples();
        else if (osFactor == 4)
            osLat = dryOs4L.latencySamples();
        return stftSize + osLat + limiter.latency();
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;

void Engine::prepare(double sampleRate, int) { impl_->prepare(sampleRate); }

void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }

void Engine::setParams(const Params& params) noexcept HBA_NONBLOCKING {
    // Freeze stftSize and osFactor during process() so host latency & bypass dryDelay_ never desync on the audio
    // thread; quality / FFT / oversampling changes take effect atomically in prepare().
    impl_->params = params;
}

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }

void Engine::setLutCurve(const MapCurve& curve) noexcept HBA_NONBLOCKING {
    if (impl_->lutCurve == curve)
        return;
    impl_->lutCurve = curve;
    impl_->lutTable.build(curve);
    ++impl_->lutVersion;
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING { return impl_->latency(); }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sr; }
const EngineTelemetry& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }
const LutAdaa2Table& Engine::lutTable() const noexcept HBA_NONBLOCKING { return impl_->lutTable; }

namespace {

// How long a module keeps sounding once its input falls silent: `fixedSeconds`, then `tauSeconds` for each factor of
// e its ring has to fall, from `peak` times a full-scale input down to the floor.
struct SlotTail {
    double fixedSeconds = 0.0;
    double tauSeconds = 0.0;
    double peak = 1.0;
};

constexpr auto kSlotTails = std::to_array<SlotTail>({
    {0.0, 0.0, 1.0},       // Bypass
    {0.005, 0.010, 4.0},   // LUT-ADAA: its 16 Hz DC blocker
    {0.035, 0.030, 2.0},   // Loopback FM: a delay of up to 31.8 ms, then 0.32 a round
    {0.010, 0.045, 200.0}, // Schumann PLL: its gate follows the input down at 45 ms, from 32 x 2.2 x its SVF's Q
    {0.010, 0.035, 4.0},   // Rattle SAV: its modes decay at 2 / damp, damp >= 68.6 /s
    {0.0, 0.100, 4.0},     // Z-Plane: its slowest peak rings at 2QA / w0 = 0.08 s (95 Hz, Q 10.4, +14.4 dB)
    {1.570, 0.0, 1.0},     // Post-P1: it keeps its noise floor open until its 80 ms follower falls from 32 to 1e-7
    {0.005, 0.010, 4.0},   // Spice ADAA2: its 22 Hz DC blocker and shelves
    {0.060, 0.005, 4.0},   // Transient Chirp: sixteen allpass poles at 110 Hz or above
    {0.020, 0.050, 2.0},   // Bode Shift: feedback <= 0.68 round a Hilbert pair whose 40 Hz transition rings ~0.035 s
    {0.030, 0.001, 1.0},   // Rate+Follow: two clock ticks at 80 Hz or above
    {0.035, 0.100, 2.0},   // 12-Pole Phaser: feedback <= 0.78 round 12 allpasses, slowest near 50 Hz at ~0.09 s
});
static_assert(kSlotTails.size() == static_cast<std::size_t>(ModuleKind::count),
              "Every module needs its tail in kSlotTails, or Engine::tailSeconds reports it silent");

} // namespace

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    const auto reach = [&](ParamId id, bool highest) {
        const auto dest = *modDestFor(id);
        const auto [lo, hi] = ModMatrix::bounds(routes, dest);
        return applyMod(dest, static_cast<double>(params[id]), highest ? hi : lo);
    };
    if (params.choice(ParamId::auditionLoop) != static_cast<int>(AuditionLoop::off) ||
        reach(ParamId::busFeedback, true) > 0.0)
        return std::numeric_limits<double>::infinity();

    const auto& d = *impl_;
    // A ring falls to -90 dBFS from as high as every gain after it lifts it, the SVF's resonant peak included.
    const double q = law::filterQFromRes(reach(ParamId::filterRes, true));
    const double master = std::pow(10.0, 90.0 / 20.0) * std::max(1.0, q) *
                          hba::dsp::dbToGain(std::max(0.0, reach(ParamId::outputGain, true))) *
                          std::max(1.0, reach(ParamId::width, true));
    double range = master;
    double slotSeconds = 0.0;
    for (int lane = 0; lane < kLaneCount; ++lane) {
        const double laneRange = master * hba::dsp::dbToGain(std::max(0.0, reach(laneGainParam(lane), true))) *
                                 std::max(1.0, reach(laneWidthParam(lane), true));
        double laneSeconds = 0.0;
        for (int s = 0; s < kSlotsPerLane; ++s) {
            const auto& tail = kSlotTails[static_cast<std::size_t>(params.choice(laneModParam(lane, s)))];
            laneSeconds += tail.fixedSeconds + tail.tauSeconds * std::log(tail.peak * laneRange);
        }
        range = std::max(range, laneRange);
        slotSeconds = std::max(slotSeconds, laneSeconds);
    }
    // The SVF rings at its corner with an envelope of time constant 2Q/w0.
    const double w0 = kTwoPi * law::clampFilterHz(reach(ParamId::filterHz, false), d.sr);
    const double filterRing = 2.0 * q / w0 * std::log(range);
    // The STN split spreads an input over one more FFT past the latency.
    const double frameSeconds = static_cast<double>(d.latency() + d.stftSize) / d.sr;
    // The crossovers, the oversamplers and the Sub Shield settle within this.
    constexpr double kGuardSeconds = 0.15;
    return frameSeconds + slotSeconds + filterRing + kGuardSeconds;
}

void Engine::process(const float* inL, const float* inR, float* outL, float* outR, int numSamples,
                     const TransportState& transport, const MidiState& midi, const float* scL,
                     const float* scR) noexcept HBA_NONBLOCKING {
    if (numSamples <= 0 || outL == nullptr || outR == nullptr)
        return;

    const hba::dsp::ScopedFlushDenormals noDenormals;
    auto& d = *impl_;
    const double sr = d.sr;
    const double dt = 1.0 / sr;
    const double bpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, kMinBpm, kMaxBpm) : 128.0;
    const double beatsPerSec = bpm / 60.0;
    const double beatsPerSample = beatsPerSec * dt;

    // Handle MIDI note-on / gate edge for Retrig and Envelope modulators.
    if (midi.noteOn || (midi.gate && !d.prevGate)) {
        d.noteAgeSec = 0.0;
        d.noteAgeBeats = 0.0;
        // A block folds its notes into one state, so a note can start here already let go.
        d.releasePpq = midi.gate ? -1.0 : 0.0;
        ++d.noteSeed;
    } else if (!midi.gate && d.prevGate) {
        d.releasePpq = d.noteAgeBeats;
    }
    d.prevGate = midi.gate;

    const bool anySolo =
        d.params.on(ParamId::laneASolo) || d.params.on(ParamId::laneBSolo) || d.params.on(ParamId::laneCSolo);
    std::array<double, kLaneCount> targetLaneMute{};
    for (int lane = 0; lane < kLaneCount; ++lane) {
        const bool muted = d.params.on(laneMuteParam(lane));
        const bool soloed = d.params.on(laneSoloParam(lane));
        const bool audible = anySolo ? (soloed && !muted) : !muted;
        targetLaneMute[static_cast<std::size_t>(lane)] = audible ? 1.0 : 0.0;
    }

    const auto splitMode = static_cast<SplitMode>(d.params.choice(ParamId::splitMode));
    const auto filterMode = static_cast<FilterMode>(d.params.choice(ParamId::filterMode));
    const auto auditionLoop = static_cast<AuditionLoop>(d.params.choice(ParamId::auditionLoop));
    const bool subShieldOn = d.params.on(ParamId::subShield);
    const bool limitOn = d.params.on(ParamId::limit);
    const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(d.params[ParamId::ceiling]));

    std::array<std::array<ModuleKind, kSlotsPerLane>, kLaneCount> slotKinds{};
    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (int s = 0; s < kSlotsPerLane; ++s) {
            slotKinds[static_cast<std::size_t>(lane)][static_cast<std::size_t>(s)] =
                static_cast<ModuleKind>(d.params.choice(laneModParam(lane, s)));
        }
    }

    const double smoothFast = hba::dsp::onePoleCoef(0.004, dt);
    const double smoothParam = hba::dsp::onePoleCoef(0.008, dt);
    const double splitFadeStep = dt / 0.008;
    const hba::dsp::SvfMix filterTarget = filterOutputs(filterMode);
    const double envAtk = hba::dsp::onePoleCoef(0.003, dt);
    const double envRel = hba::dsp::onePoleCoef(0.065, dt);
    const double lvlRel = hba::dsp::onePoleCoef(0.050, dt);

    const double midiHz = hba::dsp::midiToHz(static_cast<double>(std::clamp(midi.lastNote, 12, 115)));
    const int delayMask = d.stftSize - 1;

    float blockInPeak = 0.0f;
    float blockOutPeakL = 0.0f;
    float blockOutPeakR = 0.0f;
    double blockOutEnergy = 0.0;
    double blockMinLimGain = 1.0;

    // Control-rate modulation evaluation (every 16 samples) keeps CPU tight & modulation crisp.
    ModValues modSources{};
    ModSums modSums{};
    const auto evalMods = [&](double curBeat) noexcept HBA_NONBLOCKING {
        LaneClock clk{};
        clk.hostPpq = curBeat;
        clk.notePpq = d.noteAgeBeats;
        clk.freeSec = d.freeSec;
        clk.noteSec = d.noteAgeSec;
        clk.releasePpq = d.releasePpq;
        clk.seed = d.noteSeed;

        // Pass 1: seed with previous-step mod sends + live external/macro sources to resolve modulated Mod 1..6 &
        // Motion.
        for (int m = 0; m < kModCount; ++m)
            modSources[modulatorSource(m)] = d.prevModSend[static_cast<std::size_t>(m)];
        modSources[ModSource::envA] = std::clamp(d.laneEnv[0], 0.0, 1.0);
        modSources[ModSource::envB] = std::clamp(d.laneEnv[1], 0.0, 1.0);
        modSources[ModSource::envC] = std::clamp(d.laneEnv[2], 0.0, 1.0);
        modSources[ModSource::sideEnv] = std::clamp(d.sideEnv, 0.0, 1.0);
        modSources[ModSource::centroid] = static_cast<double>(d.stn.centroid());
        modSources[ModSource::flux] = static_cast<double>(d.stn.flux());
        modSources[ModSource::wheel] = std::clamp(static_cast<double>(midi.wheel), 0.0, 1.0);
        modSources[ModSource::pressure] = std::clamp(static_cast<double>(midi.pressure), 0.0, 1.0);
        modSources[ModSource::note] = std::clamp((static_cast<double>(midi.lastNote) - 60.0) / 36.0, -1.0, 1.0);
        for (int k = 0; k < kMacroCount; ++k)
            modSources[macroSource(k)] = static_cast<double>(d.params[macroParam(k)]);

        sumModRoutes(d.routes, modSources, modSums);

        ModConfigs cfgs = modConfigs(d.params);
        for (int m = 0; m < kModCount; ++m) {
            auto& cfg = cfgs[static_cast<std::size_t>(m)];
            cfg.speed = modSums.read(modParam(m, ModField::speed), cfg.speed);
            cfg.swing = modSums.read(modParam(m, ModField::swing), cfg.swing);
            cfg.phaseDeg = modSums.read(modParam(m, ModField::phase), cfg.phaseDeg);
            cfg.depth = modSums.read(modParam(m, ModField::depth), cfg.depth);
            cfg.hz = modSums.read(modParam(m, ModField::hz), cfg.hz);
        }
        const double playedMotion =
            std::clamp(modSums.read(ParamId::motion, static_cast<double>(d.params[ParamId::motion])), 0.0, 1.0);

        for (int m = 0; m < kModCount; ++m) {
            const auto mu = static_cast<std::size_t>(m);
            const double val = d.modPlayback[mu].send(cfgs, d.modCurves, m, clk, playedMotion);
            const auto lt = hba::dsp::resolveLaneTime(cfgs, m);
            const double ph = hba::dsp::resolveLanePhase(cfgs, m, clk);
            double rawClock = clk.hostPpq;
            switch (lt.mode) {
            case hba::dsp::LaneMode::freeRun:
                rawClock = clk.freeSec;
                break;
            case hba::dsp::LaneMode::freeRetrig:
                rawClock = clk.noteSec;
                break;
            case hba::dsp::LaneMode::retrig:
            case hba::dsp::LaneMode::oneShot:
                rawClock = clk.notePpq;
                break;
            case hba::dsp::LaneMode::sync:
                rawClock = clk.hostPpq;
                break;
            }
            d.prevModSend[mu] = val;
            modSources[modulatorSource(m)] = val;
            d.telemetry.modOutputs[mu] = static_cast<float>(val);
            d.telemetry.modPhases[mu] = static_cast<float>(ph - std::floor(ph));
            d.telemetry.modTimes[mu] = lt;
            d.telemetry.modClocks[mu] = rawClock;
        }

        // Pass 2: sum final routes using the freshly evaluated Mod 1..6 sends.
        sumModRoutes(d.routes, modSources, modSums);
    };

    double curBeat = (transport.playing && transport.hasPpq) ? transport.ppq : d.internalBeat;

    double tgtMix = 1.0;
    double tgtOutGain = 1.0;
    double tgtBusFb = 0.0;
    double tgtFilterHz = 16000.0;
    double tgtFilterRes = 0.10;
    double tgtTiltDb = 0.0;
    double tgtWidth = 1.0;
    double tgtSplitLowHz = 180.0;
    double tgtSplitHighHz = 2400.0;
    double tgtSubSplit = 95.0;
    double tgtSplitFocus = 0.55;
    double tgtPerfX = 0.0;
    double tgtPerfY = 0.0;
    double tgtCurveDrive = 0.45;
    std::array<double, kLaneCount> tgtLaneGain{1.0, 1.0, 1.0};
    std::array<double, kLaneCount> tgtLaneWidth{1.0, 1.0, 1.0};
    std::array<std::array<double, kSlotsPerLane>, kLaneCount> slotAmt{};
    std::array<std::array<double, kSlotsPerLane>, kLaneCount> slotTone{};
    std::array<std::array<double, kSlotsPerLane>, kLaneCount> slotChar{};

    const auto updateControlTargets = [&]() noexcept HBA_NONBLOCKING {
        tgtMix = std::clamp(modSums.read(ParamId::mix, static_cast<double>(d.params[ParamId::mix])), 0.0, 1.0);
        tgtOutGain =
            hba::dsp::dbToGain(modSums.read(ParamId::outputGain, static_cast<double>(d.params[ParamId::outputGain])));
        tgtBusFb = std::clamp(modSums.read(ParamId::busFeedback, static_cast<double>(d.params[ParamId::busFeedback])),
                              0.0, 0.75);
        tgtFilterHz =
            law::clampFilterHz(modSums.read(ParamId::filterHz, static_cast<double>(d.params[ParamId::filterHz])), sr);
        tgtFilterRes =
            std::clamp(modSums.read(ParamId::filterRes, static_cast<double>(d.params[ParamId::filterRes])), 0.0, 0.90);
        tgtTiltDb =
            std::clamp(modSums.read(ParamId::toneTilt, static_cast<double>(d.params[ParamId::toneTilt])), -12.0, 12.0);
        tgtWidth = std::clamp(modSums.read(ParamId::width, static_cast<double>(d.params[ParamId::width])), 0.0, 2.0);
        tgtSplitLowHz = law::clampSplitLowHz(
            modSums.read(ParamId::splitLowHz, static_cast<double>(d.params[ParamId::splitLowHz])), sr);
        tgtSplitHighHz = law::clampSplitHighHz(
            tgtSplitLowHz, modSums.read(ParamId::splitHighHz, static_cast<double>(d.params[ParamId::splitHighHz])), sr);
        tgtSubSplit =
            law::clampSubSplitHz(modSums.read(ParamId::subSplit, static_cast<double>(d.params[ParamId::subSplit])), sr);
        tgtSplitFocus =
            std::clamp(modSums.read(ParamId::splitFocus, static_cast<double>(d.params[ParamId::splitFocus])), 0.0, 1.0);
        tgtPerfX = std::clamp(modSums.read(ParamId::perfX, static_cast<double>(d.params[ParamId::perfX])), -1.0, 1.0);
        tgtPerfY = std::clamp(modSums.read(ParamId::perfY, static_cast<double>(d.params[ParamId::perfY])), -1.0, 1.0);
        tgtCurveDrive =
            std::clamp(modSums.read(ParamId::curveDrive, static_cast<double>(d.params[ParamId::curveDrive])), 0.0, 1.0);

        for (int lane = 0; lane < kLaneCount; ++lane) {
            const auto lu = static_cast<std::size_t>(lane);
            tgtLaneGain[lu] = hba::dsp::dbToGain(
                modSums.read(laneGainParam(lane), static_cast<double>(d.params[laneGainParam(lane)])));
            tgtLaneWidth[lu] = std::clamp(
                modSums.read(laneWidthParam(lane), static_cast<double>(d.params[laneWidthParam(lane)])), 0.0, 2.0);
            for (int s = 0; s < kSlotsPerLane; ++s) {
                const auto su = static_cast<std::size_t>(s);
                const double baseAmt =
                    modSums.read(laneAmtParam(lane, s), static_cast<double>(d.params[laneAmtParam(lane, s)]));
                const double baseTone =
                    modSums.read(laneToneParam(lane, s), static_cast<double>(d.params[laneToneParam(lane, s)]));
                const double baseChar =
                    modSums.read(laneCharParam(lane, s), static_cast<double>(d.params[laneCharParam(lane, s)]));
                slotAmt[lu][su] = std::clamp(baseAmt + 0.30 * d.smPerfY, 0.0, 1.0);
                slotTone[lu][su] = std::clamp(baseTone + 0.35 * d.smPerfX, 0.0, 1.0);
                slotChar[lu][su] = std::clamp(baseChar + 0.25 * d.smPerfY, 0.0, 1.0);
            }
        }
    };

    dsp::SlotContext slotCtx{};
    slotCtx.osRate = sr * static_cast<double>(d.osFactor);
    slotCtx.midiHz = midiHz;
    slotCtx.midiActive = midi.gate;
    slotCtx.lutTable = &d.lutTable;
    slotCtx.lutVersion = d.lutVersion;

    for (int i = 0; i < numSamples; ++i) {
        if ((i & 15) == 0) {
            evalMods(curBeat);
            updateControlTargets();
        }

        // Smooth continuous parameters per sample (zipper-free).
        d.smMix += smoothParam * (tgtMix - d.smMix);
        d.smOutGain += smoothParam * (tgtOutGain - d.smOutGain);
        d.smBusFb += smoothParam * (tgtBusFb - d.smBusFb);
        d.smFilterHz += smoothParam * (tgtFilterHz - d.smFilterHz);
        d.smFilterRes += smoothParam * (tgtFilterRes - d.smFilterRes);
        d.smTiltDb += smoothParam * (tgtTiltDb - d.smTiltDb);
        d.smWidth += smoothParam * (tgtWidth - d.smWidth);
        d.smSplitLowHz += smoothParam * (tgtSplitLowHz - d.smSplitLowHz);
        d.smSplitHighHz += smoothParam * (tgtSplitHighHz - d.smSplitHighHz);
        d.smSubSplit += smoothParam * (tgtSubSplit - d.smSubSplit);
        d.smPerfX += smoothParam * (tgtPerfX - d.smPerfX);
        d.smPerfY += smoothParam * (tgtPerfY - d.smPerfY);
        d.smCurveDrive += smoothParam * (tgtCurveDrive - d.smCurveDrive);
        slotCtx.curveDrive = d.smCurveDrive;

        for (int lane = 0; lane < kLaneCount; ++lane) {
            const auto lu = static_cast<std::size_t>(lane);
            d.smLaneGain[lu] += smoothParam * (tgtLaneGain[lu] - d.smLaneGain[lu]);
            d.smLaneWidth[lu] += smoothParam * (tgtLaneWidth[lu] - d.smLaneWidth[lu]);
            d.laneMuteGain[lu] += smoothFast * (targetLaneMute[lu] - d.laneMuteGain[lu]);
            for (int s = 0; s < kSlotsPerLane; ++s) {
                const auto su = static_cast<std::size_t>(s);
                d.smSlotAmt[lu][su] += smoothParam * (slotAmt[lu][su] - d.smSlotAmt[lu][su]);
                d.smSlotTone[lu][su] += smoothParam * (slotTone[lu][su] - d.smSlotTone[lu][su]);
                d.smSlotChar[lu][su] += smoothParam * (slotChar[lu][su] - d.smSlotChar[lu][su]);
            }
        }

        float xL = (inL != nullptr && std::isfinite(inL[i])) ? inL[i] : 0.0f;
        float xR = (inR != nullptr && std::isfinite(inR[i])) ? inR[i] : xL;
        if (auditionLoop != AuditionLoop::off) {
            float aL = 0.0f, aR = 0.0f;
            d.audition.processSample(auditionLoop, curBeat, bpm, aL, aR);
            xL += aL;
            xR += aR;
        }
        xL = std::clamp(xL, -16.0f, 16.0f);
        xR = std::clamp(xR, -16.0f, 16.0f);

        blockInPeak = std::max(blockInPeak, std::max(std::abs(xL), std::abs(xR)));

        const auto dp = static_cast<std::size_t>(d.inDelayPos);
        const double delayedL = d.inDelayL[dp];
        const double delayedR = d.inDelayR[dp];
        d.inDelayL[dp] = static_cast<double>(xL);
        d.inDelayR[dp] = static_cast<double>(xR);
        d.inDelayPos = (d.inDelayPos + 1) & delayMask;

        if (splitMode != d.activeSplit && d.splitFade >= 1.0)
            d.startSplit(splitMode);

        // Run STN splitter (full 3-IFFT synthesis in STN mode, light 1-FFT analyzer in other modes).
        float stnAL = 0.0f, stnAR = 0.0f, stnBL = 0.0f, stnBR = 0.0f, stnCL = 0.0f, stnCR = 0.0f;
        d.stn.processSample(xL, xR, d.playsStn(), splitMode, static_cast<float>(tgtSplitFocus), d.smSplitLowHz,
                            d.smSplitHighHz, stnAL, stnAR, stnBL, stnBR, stnCL, stnCR);

        const auto playSplit = [&](SplitMode mode) noexcept HBA_NONBLOCKING {
            SplitLanes to{.dryL = delayedL, .dryR = delayedR};
            switch (mode) {
            case SplitMode::stn:
                to.left[0] = static_cast<double>(stnAL);
                to.right[0] = static_cast<double>(stnAR);
                to.left[1] = static_cast<double>(stnBL);
                to.right[1] = static_cast<double>(stnBR);
                to.left[2] = static_cast<double>(stnCL);
                to.right[2] = static_cast<double>(stnCR);
                break;
            case SplitMode::threeBand: {
                if (std::abs(d.smSplitLowHz - d.cachedSplitLowHz) > 1.0e-6) {
                    d.cachedSplitLowC = hba::dsp::butterworth(d.smSplitLowHz, sr);
                    d.cachedSplitLowHz = d.smSplitLowHz;
                }
                if (std::abs(d.smSplitHighHz - d.cachedSplitHighHz) > 1.0e-6) {
                    d.cachedSplitHighC = hba::dsp::butterworth(d.smSplitHighHz, sr);
                    d.cachedSplitHighHz = d.smSplitHighHz;
                }
                d.threeBandL.process(d.cachedSplitLowC, d.cachedSplitHighC, delayedL, to.left[0], to.left[1],
                                     to.left[2]);
                d.threeBandR.process(d.cachedSplitLowC, d.cachedSplitHighC, delayedR, to.right[0], to.right[1],
                                     to.right[2]);
                // Phase-matched dry carries AP_hi(AP_lo(x)) == low + mid + high (zero crossover notch at 50% mix!).
                to.dryL = to.left[0] + to.left[1] + to.left[2];
                to.dryR = to.right[0] + to.right[1] + to.right[2];
                break;
            }
            case SplitMode::msSub: {
                if (std::abs(d.smSplitLowHz - d.cachedSplitLowHz) > 1.0e-6) {
                    d.cachedSplitLowC = hba::dsp::butterworth(d.smSplitLowHz, sr);
                    d.cachedSplitLowHz = d.smSplitLowHz;
                }
                double subL = 0.0, hiL = 0.0, subR = 0.0, hiR = 0.0;
                d.msSplitL.process(d.cachedSplitLowC, delayedL, subL, hiL);
                d.msSplitR.process(d.cachedSplitLowC, delayedR, subR, hiR);
                const double mid = 0.5 * (hiL + hiR);
                const double side = 0.5 * (hiL - hiR);
                to.left[0] = subL;
                to.right[0] = subR;
                to.left[1] = mid;
                to.right[1] = mid;
                to.left[2] = side;
                to.right[2] = -side;
                // Exact unity sum: Lane A + Lane B + Lane C == AP_lo(delayedL, delayedR).
                to.dryL = subL + hiL;
                to.dryR = subR + hiR;
                break;
            }
            case SplitMode::parallel: {
                // 1/3 normalized bus split guarantees exact 0.0 dB unity reconstruction when all 3 lanes bypass.
                constexpr double kThird = 1.0 / 3.0;
                for (int lane = 0; lane < kLaneCount; ++lane) {
                    to.left[static_cast<std::size_t>(lane)] = delayedL * kThird;
                    to.right[static_cast<std::size_t>(lane)] = delayedR * kThird;
                }
                break;
            }
            }
            return to;
        };
        SplitLanes lanes = playSplit(d.activeSplit);
        if (d.splitFade < 1.0) {
            const SplitLanes old = playSplit(d.outgoingSplit);
            if (d.splitWait > 0)
                --d.splitWait;
            else
                d.splitFade = std::min(1.0, d.splitFade + splitFadeStep);
            const auto fade = [w = d.splitFade](double from, double& to) noexcept HBA_NONBLOCKING {
                to = (1.0 - w) * from + w * to;
            };
            for (std::size_t lane = 0; lane < static_cast<std::size_t>(kLaneCount); ++lane) {
                fade(old.left[lane], lanes.left[lane]);
                fade(old.right[lane], lanes.right[lane]);
            }
            fade(old.dryL, lanes.dryL);
            fade(old.dryR, lanes.dryR);
        }
        auto& laneL = lanes.left;
        auto& laneR = lanes.right;
        double dryL = lanes.dryL;
        double dryR = lanes.dryR;

        // Track pre-module per-lane envelopes for cross-lane Env A/B/C and external Side Env modulation sources.
        for (int lane = 0; lane < kLaneCount; ++lane) {
            const auto lu = static_cast<std::size_t>(lane);
            const double peak = std::max(std::abs(laneL[lu]), std::abs(laneR[lu]));
            const double coef = peak > d.laneEnv[lu] ? envAtk : envRel;
            d.laneEnv[lu] += coef * (peak - d.laneEnv[lu]);
        }
        {
            const double sL = (scL != nullptr && std::isfinite(scL[i])) ? std::abs(static_cast<double>(scL[i])) : 0.0;
            const double sR = (scR != nullptr && std::isfinite(scR[i])) ? std::abs(static_cast<double>(scR[i])) : sL;
            const double scPeak = std::clamp(std::max(sL, sR), 0.0, 2.0);
            const double coef = scPeak > d.sideEnv ? envAtk : envRel;
            d.sideEnv += coef * (scPeak - d.sideEnv);
        }

        // Inject guarded cross-lane ring feedback (C -> A -> B -> C) when busFeedback > 0.
        if (d.smBusFb > 1.0e-5) {
            const double fbScale = 0.42 * d.smBusFb;
            laneL[0] = hba::dsp::softS1Limit(laneL[0] + fbScale * d.fbL[2], 2.0);
            laneR[0] = hba::dsp::softS1Limit(laneR[0] + fbScale * d.fbR[2], 2.0);
            laneL[1] = hba::dsp::softS1Limit(laneL[1] + fbScale * d.fbL[0], 2.0);
            laneR[1] = hba::dsp::softS1Limit(laneR[1] + fbScale * d.fbR[0], 2.0);
            laneL[2] = hba::dsp::softS1Limit(laneL[2] + fbScale * d.fbL[1], 2.0);
            laneR[2] = hba::dsp::softS1Limit(laneR[2] + fbScale * d.fbR[1], 2.0);
        }

        auto runLaneSlots = [&](int lane, double& l, double& r) noexcept HBA_NONBLOCKING {
            const auto lu = static_cast<std::size_t>(lane);
            for (int s = 0; s < kSlotsPerLane; ++s) {
                const auto su = static_cast<std::size_t>(s);
                d.slots[lu][su].process(slotKinds[lu][su], l, r, d.smSlotAmt[lu][su], d.smSlotTone[lu][su],
                                        d.smSlotChar[lu][su], slotCtx);
            }
        };

        if (d.osFactor == 1) {
            for (int lane = 0; lane < kLaneCount; ++lane) {
                const auto lu = static_cast<std::size_t>(lane);
                runLaneSlots(lane, laneL[lu], laneR[lu]);
            }
        } else {
            const int factor = d.osFactor;
            std::array<float, 4> bufL{};
            std::array<float, 4> bufR{};
            for (int lane = 0; lane < kLaneCount; ++lane) {
                const auto lu = static_cast<std::size_t>(lane);
                auto& osL = (factor == 4) ? d.laneOs4L[lu] : d.laneOs2L[lu];
                auto& osR = (factor == 4) ? d.laneOs4R[lu] : d.laneOs2R[lu];
                osL.up(static_cast<float>(laneL[lu]), bufL.data());
                osR.up(static_cast<float>(laneR[lu]), bufR.data());
                for (int k = 0; k < factor; ++k) {
                    double sL = static_cast<double>(bufL[static_cast<std::size_t>(k)]);
                    double sR = static_cast<double>(bufR[static_cast<std::size_t>(k)]);
                    runLaneSlots(lane, sL, sR);
                    bufL[static_cast<std::size_t>(k)] = static_cast<float>(sL);
                    bufR[static_cast<std::size_t>(k)] = static_cast<float>(sR);
                }
                laneL[lu] = static_cast<double>(osL.down(bufL.data()));
                laneR[lu] = static_cast<double>(osR.down(bufR.data()));
            }
            // Match dry HIIR phase identically so parallel Mix=50% never comb-filters!
            auto& dOsL = (factor == 4) ? d.dryOs4L : d.dryOs2L;
            auto& dOsR = (factor == 4) ? d.dryOs4R : d.dryOs2R;
            dOsL.up(static_cast<float>(dryL), bufL.data());
            dOsR.up(static_cast<float>(dryR), bufR.data());
            dryL = static_cast<double>(dOsL.down(bufL.data()));
            dryR = static_cast<double>(dOsR.down(bufR.data()));
        }

        double wetL = 0.0;
        double wetR = 0.0;
        for (int lane = 0; lane < kLaneCount; ++lane) {
            const auto lu = static_cast<std::size_t>(lane);
            const double mid = 0.5 * (laneL[lu] + laneR[lu]);
            const double side = 0.5 * (laneL[lu] - laneR[lu]) * d.smLaneWidth[lu];
            const double gain = d.smLaneGain[lu] * d.laneMuteGain[lu];
            const double outLaneL = (mid + side) * gain;
            const double outLaneR = (mid - side) * gain;

            d.fbL[lu] = d.fbDcL[lu].process(hba::dsp::softS1Limit(outLaneL, 1.4));
            d.fbR[lu] = d.fbDcR[lu].process(hba::dsp::softS1Limit(outLaneR, 1.4));

            const double lvl = std::max(std::abs(outLaneL), std::abs(outLaneR));
            d.laneLevelSmooth[lu] += (lvl > d.laneLevelSmooth[lu] ? envAtk : lvlRel) * (lvl - d.laneLevelSmooth[lu]);

            wetL += outLaneL;
            wetR += outLaneR;
        }

        if (std::abs(d.smFilterHz - d.cachedPostHz) > 1.0e-6 || std::abs(d.smFilterRes - d.cachedPostRes) > 1.0e-6) {
            d.cachedPostC = hba::dsp::SvfCoefs::make(d.smFilterHz, law::filterQFromRes(d.smFilterRes), sr);
            d.cachedPostHz = d.smFilterHz;
            d.cachedPostRes = d.smFilterRes;
        }
        const auto& postC = d.cachedPostC;
        d.filterMix = fadeStep(d.filterMix, filterTarget, smoothParam);
        const hba::dsp::SvfMix filterMix{d.filterMix.m0, d.filterMix.m1 * postC.k, d.filterMix.m2};
        wetL = d.postSvfL.mixed(postC, wetL, filterMix);
        wetR = d.postSvfR.mixed(postC, wetR, filterMix);

        // Master exact bilinear Tilt EQ pivoted at 1 kHz.
        if (std::abs(d.smTiltDb - d.cachedTiltDb) > 1.0e-6) {
            d.cachedTiltC = law::TiltCoefs::make(d.smTiltDb, sr);
            d.cachedTiltDb = d.smTiltDb;
        }
        wetL = d.tiltL.process(d.cachedTiltC, wetL);
        wetR = d.tiltR.process(d.cachedTiltC, wetR);

        {
            const double m = 0.5 * (wetL + wetR);
            const double s = 0.5 * (wetL - wetR) * d.smWidth;
            wetL = m + s;
            wetR = m - s;
        }

        // Master LR4 Mono Sub Shield (phase-matched AP_sub on dry so parallel Mix stays notch-free!).
        if (subShieldOn && d.shieldMix <= 0.0)
            d.resetSubShield();
        d.shieldMix = fadeStep(d.shieldMix, subShieldOn ? 1.0 : 0.0, smoothParam);
        if (d.shieldMix > 0.0) {
            if (std::abs(d.smSubSplit - d.cachedSubHz) > 1.0e-6) {
                d.cachedSubC = hba::dsp::butterworth(d.smSubSplit, sr);
                d.cachedSubHz = d.smSubSplit;
            }
            double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
            d.subShieldL.process(d.cachedSubC, wetL, loL, hiL);
            d.subShieldR.process(d.cachedSubC, wetR, loR, hiR);
            const double monoSub = 0.5 * (loL + loR);
            const auto shield = [w = d.shieldMix](double& from, double to) noexcept HBA_NONBLOCKING {
                from = (1.0 - w) * from + w * to;
            };
            shield(wetL, monoSub + hiL);
            shield(wetR, monoSub + hiR);
            shield(dryL, d.drySubApL.process(d.cachedSubC, dryL));
            shield(dryR, d.drySubApR.process(d.cachedSubC, dryR));
        }

        double finalL = (dryL + d.smMix * (wetL - dryL)) * d.smOutGain;
        double finalR = (dryR + d.smMix * (wetR - dryR)) * d.smOutGain;

        // 4x Oversampled True-Peak Lookahead Limiter (constant latency whether On or Off).
        d.limiter.process(finalL, finalR, ceilingLin, limitOn ? 1.0 : 0.0);
        blockMinLimGain = std::min(blockMinLimGain, d.limiter.gain());

        const float fL = std::isfinite(finalL) ? static_cast<float>(finalL) : 0.0f;
        const float fR = std::isfinite(finalR) ? static_cast<float>(finalR) : 0.0f;
        outL[i] = fL;
        outR[i] = fR;

        blockOutPeakL = std::max(blockOutPeakL, std::abs(fL));
        blockOutPeakR = std::max(blockOutPeakR, std::abs(fR));
        blockOutEnergy += static_cast<double>(fL) * fL + static_cast<double>(fR) * fR;

        curBeat += beatsPerSample;
        d.internalBeat = curBeat;
        d.freeSec += dt;
        d.noteAgeSec += dt;
        d.noteAgeBeats += beatsPerSample;
    }

    d.telemetry.outPeakL = blockOutPeakL;
    d.telemetry.outPeakR = blockOutPeakR;
    d.telemetry.rms =
        static_cast<float>(std::sqrt(blockOutEnergy / std::max(1.0, 2.0 * static_cast<double>(numSamples))));
    d.telemetry.gainReductionDb =
        static_cast<float>(std::max(0.0, -20.0 * std::log10(std::max(blockMinLimGain, 1.0e-6))));
    d.telemetry.sounding = d.telemetry.rms > 1.0e-4f || auditionLoop != AuditionLoop::off;
    d.telemetry.sampleRate = sr;
    d.telemetry.osFactor = d.osFactor;
    d.telemetry.latencySamples = d.latency();
    for (std::size_t s = 0; s < static_cast<std::size_t>(kModSourceCount); ++s)
        d.telemetry.sourceValues[s] = static_cast<float>(modSources.values[s]);
    for (std::size_t idx = 0; idx < static_cast<std::size_t>(kModDestCount); ++idx) {
        const auto dest = static_cast<ModDest>(idx);
        const ParamId pid = modDestInfo(dest).param;
        d.telemetry.playedDests[idx] =
            static_cast<float>(applyMod(dest, static_cast<double>(d.params[pid]), modSums.values[idx]));
    }
    const auto setPlayed = [&](ParamId pid, double val) noexcept HBA_NONBLOCKING {
        if (const auto dest = modDestFor(pid))
            d.telemetry.playedDests[static_cast<std::size_t>(*dest)] = static_cast<float>(val);
    };
    setPlayed(ParamId::splitLowHz, tgtSplitLowHz);
    setPlayed(ParamId::splitHighHz, tgtSplitHighHz);
    setPlayed(ParamId::subSplit, tgtSubSplit);
    setPlayed(ParamId::filterHz, tgtFilterHz);
    for (int lane = 0; lane < kLaneCount; ++lane) {
        const auto lu = static_cast<std::size_t>(lane);
        for (int s = 0; s < kSlotsPerLane; ++s) {
            const auto su = static_cast<std::size_t>(s);
            setPlayed(laneAmtParam(lane, s), slotAmt[lu][su]);
            setPlayed(laneToneParam(lane, s), slotTone[lu][su]);
            setPlayed(laneCharParam(lane, s), slotChar[lu][su]);
        }
    }
    for (int lane = 0; lane < kLaneCount; ++lane) {
        const auto lu = static_cast<std::size_t>(lane);
        d.telemetry.laneLevel[lu] = static_cast<float>(std::clamp(d.laneLevelSmooth[lu], 0.0, 2.0));
    }
    d.telemetry.specA = d.stn.specA();
    d.telemetry.specB = d.stn.specB();
    d.telemetry.specC = d.stn.specC();

    // Update live LUT transfer probe from the first active LUT-ADAA slot (or raw input if none active).
    bool foundLut = false;
    for (int lane = 0; lane < kLaneCount && !foundLut; ++lane) {
        for (int s = 0; s < kSlotsPerLane && !foundLut; ++s) {
            const auto& slot = d.slots[static_cast<std::size_t>(lane)][static_cast<std::size_t>(s)];
            if (slot.activeIsLut()) {
                d.telemetry.lutProbeIn = static_cast<float>(slot.lastLutIn());
                foundLut = true;
            }
        }
    }
    if (!foundLut)
        d.telemetry.lutProbeIn = std::clamp(blockInPeak, 0.0f, 1.0f);
}

RenderResult renderAudition(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                            const MapCurve& lutCurve, AuditionLoop loop, double sampleRate, double bpm, int bars,
                            int qualityOverride, const std::function<bool()>& shouldCancel) {
    RenderResult res;
    const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 48000.0;
    const double safeBpm = std::isfinite(bpm) ? std::clamp(bpm, kMinBpm, kMaxBpm) : 128.0;
    const int safeBars = std::clamp(bars, 1, 16);
    const int totalSamples = static_cast<int>(std::llround(sr * (60.0 / safeBpm) * 4.0 * safeBars));

    Params p = params;
    p[ParamId::auditionLoop] = static_cast<float>(static_cast<int>(loop));
    if (qualityOverride >= 0 && qualityOverride <= 2)
        p[ParamId::quality] = static_cast<float>(qualityOverride);

    Engine engine;
    engine.setParams(p);
    engine.setRoutes(routes);
    engine.setModCurves(curves);
    engine.setLutCurve(lutCurve);
    engine.prepare(sr, 256);

    const int latency = engine.latencySamples();
    const int runSamples = totalSamples + latency;
    std::vector<float> zero(256, 0.0f);
    std::vector<float> tmpL(256, 0.0f);
    std::vector<float> tmpR(256, 0.0f);
    res.left.reserve(static_cast<std::size_t>(totalSamples));
    res.right.reserve(static_cast<std::size_t>(totalSamples));

    MidiState midi{};
    midi.gate = true;
    midi.lastNote = 41; // F2

    int produced = 0;
    double ppq = 0.0;
    const double beatsPerSample = (safeBpm / 60.0) / sr;
    while (produced < runSamples) {
        if (shouldCancel && shouldCancel())
            return {};
        const int block = std::min(256, runSamples - produced);
        TransportState tr{safeBpm, ppq, true, true};
        midi.noteOn = (produced == 0);
        engine.process(zero.data(), zero.data(), tmpL.data(), tmpR.data(), block, tr, midi);
        for (int i = 0; i < block; ++i) {
            const int sampleIdx = produced + i;
            if (sampleIdx >= latency && static_cast<int>(res.left.size()) < totalSamples) {
                res.left.push_back(tmpL[static_cast<std::size_t>(i)]);
                res.right.push_back(tmpR[static_cast<std::size_t>(i)]);
            }
        }
        produced += block;
        ppq += static_cast<double>(block) * beatsPerSample;
    }
    res.lastTelemetry = engine.telemetry();
    return res;
}

} // namespace bn
