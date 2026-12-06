// SPDX-License-Identifier: GPL-3.0-or-later
// Shared psychoacoustic and loudness primitives for Human Being Audio:
//   - Zwicker 24-band Bark critical-band scale, Terhardt absolute threshold of hearing (ATH),
//     and Schroeder simultaneous masking spreading model (Parseval-calibrated across 44.1..192 kHz).
//   - Real-time zero-allocation BarkMaskingAnalyzer using 2-for-1 stereo FFT.
//   - Offline/test-bench audible distortion (NMR / above-threshold IMD) evaluator.
//   - Sample-rate-invariant ITU-R BS.1770-4 / EBU R128 K-weighted LoudnessMeter
//     (Momentary 400 ms, Short-Term 3 s, two-stage gated Integrated LUFS, and PLR).
//
// All audio-path methods are zero-allocation, lock-free, and [[clang::nonblocking]] clean.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hba::dsp {

inline constexpr int kBarkCount = 24;
inline constexpr double kDefaultReferenceSplDb = 96.0;
inline constexpr double kMinPowerFloor = 1.0e-18;
inline constexpr double kMinLufs = -120.0;

// Zwicker 24 critical-band edges (Hz) covering 20 Hz .. 20 kHz.
inline constexpr std::array<double, kBarkCount + 1> kBarkEdgesHz{
    20.0,   100.0,  200.0,  300.0,  400.0,  510.0,  630.0,  770.0,  920.0,  1080.0, 1270.0,  1480.0,  1720.0,
    2000.0, 2320.0, 2700.0, 3150.0, 3700.0, 4400.0, 5300.0, 6400.0, 7700.0, 9500.0, 12000.0, 20000.0,
};

// Zwicker 24 critical-band center frequencies (Hz).
inline constexpr std::array<double, kBarkCount> kBarkCentersHz{
    50.0,   150.0,  250.0,  350.0,  450.0,  570.0,  700.0,  840.0,  1000.0, 1170.0, 1370.0,  1600.0,
    1850.0, 2150.0, 2500.0, 2900.0, 3400.0, 4000.0, 4800.0, 5800.0, 7000.0, 8500.0, 10500.0, 15500.0,
};

// Zwicker & Terhardt (1980) analytical critical-band rate (Bark) for frequency in Hz.
inline double hzToBark(double hz) noexcept HBA_NONBLOCKING {
    const double f = std::isfinite(hz) ? std::max(hz, 0.0) : 0.0;
    const double r = f / 7500.0;
    return 13.0 * std::atan(0.00076 * f) + 3.5 * std::atan(r * r);
}

// Terhardt (1979) Absolute Threshold of Hearing (ATH) in dB SPL at frequency `hz`.
inline double terhardtAthDbSpl(double hz) noexcept HBA_NONBLOCKING {
    const double fKhz = std::clamp(std::isfinite(hz) ? hz : 1000.0, 20.0, 20000.0) * 0.001;
    const double low = 3.64 * std::pow(fKhz, -0.8);
    const double dip = -6.5 * std::exp(-0.6 * (fKhz - 3.3) * (fKhz - 3.3));
    const double high = 1.0e-3 * fKhz * fKhz * fKhz * fKhz;
    return std::clamp(low + dip + high, -12.0, 90.0);
}

// Absolute Threshold of Hearing converted to digital dBFS for a given 0 dBFS calibration (default 96 dB SPL).
inline double terhardtAthDbfs(double hz, double referenceSplDb = kDefaultReferenceSplDb) noexcept HBA_NONBLOCKING {
    const double ref = std::isfinite(referenceSplDb) ? referenceSplDb : kDefaultReferenceSplDb;
    return terhardtAthDbSpl(hz) - ref;
}

// Schroeder (1979) basilar-membrane spreading function in dB as a function of dz = z_maskee - z_masker (Bark).
// Peaks at 0.000 dB at dz = 0, slopes ~-10 dB/Bark upward (dz > 0) and ~-25 dB/Bark downward (dz < 0).
inline double schroederSpreadingDb(double deltaBark) noexcept HBA_NONBLOCKING {
    const double dz = (std::isfinite(deltaBark) ? deltaBark : 0.0) + 0.474;
    return 15.81 + 7.5 * dz - 17.5 * std::sqrt(1.0 + dz * dz);
}

// Precomputes the row-normalized 24x24 Schroeder spreading power matrix (S[dst][src]).
inline std::array<std::array<double, kBarkCount>, kBarkCount> makeSpreadingMatrix() noexcept HBA_NONBLOCKING {
    std::array<std::array<double, kBarkCount>, kBarkCount> mat{};
    for (int dst = 0; dst < kBarkCount; ++dst) {
        double rowSum = 0.0;
        for (int src = 0; src < kBarkCount; ++src) {
            const double db = schroederSpreadingDb(static_cast<double>(dst - src));
            const double w = std::pow(10.0, db * 0.1);
            mat[static_cast<std::size_t>(dst)][static_cast<std::size_t>(src)] = w;
            rowSum += w;
        }
        const double inv = rowSum > 0.0 ? 1.0 / rowSum : 1.0;
        for (int src = 0; src < kBarkCount; ++src)
            mat[static_cast<std::size_t>(dst)][static_cast<std::size_t>(src)] *= inv;
    }
    return mat;
}

// Computes simultaneous auditory masking threshold power per Bark band from Parseval band powers.
// Uses Johnston (1988) tonality-interpolated masking offset (tone-masking-noise vs noise-masking-tone)
// combined with the Terhardt absolute threshold of hearing floor.
inline void computeBarkMasking(const std::array<double, kBarkCount>& bandPower, double tonality01,
                               const std::array<std::array<double, kBarkCount>, kBarkCount>& spreadMatrix,
                               const std::array<double, kBarkCount>& athPower,
                               std::array<double, kBarkCount>& maskPower) noexcept HBA_NONBLOCKING {
    const double alpha = std::isfinite(tonality01) ? std::clamp(tonality01, 0.0, 1.0) : 0.5;
    for (int dst = 0; dst < kBarkCount; ++dst) {
        const auto d = static_cast<std::size_t>(dst);
        double spread = 0.0;
        for (int src = 0; src < kBarkCount; ++src) {
            const auto s = static_cast<std::size_t>(src);
            const double p = std::isfinite(bandPower[s]) ? std::max(bandPower[s], 0.0) : 0.0;
            spread += spreadMatrix[d][s] * p;
        }
        // Tone-masking-noise offset (14.5 + 0.5*z dB, ~15..26 dB) vs noise-masking-tone (5.5 dB).
        const double toneOffsetDb = 14.5 + 0.5 * static_cast<double>(dst);
        const double noiseOffsetDb = 5.5;
        const double offsetDb = alpha * toneOffsetDb + (1.0 - alpha) * noiseOffsetDb;
        const double masked = spread * std::pow(10.0, -offsetDb * 0.1);
        maskPower[d] = std::max(masked, athPower[d]);
    }
}

// Real-time, zero-allocation, Parseval-calibrated 24-band Bark simultaneous masking analyzer.
// Uses 2-for-1 stereo FFT (1024-pt at <= 60 kHz, 2048-pt at > 60 kHz) with fractional bin-edge
// weighting so band energy conservation holds strictly across 44.1 .. 192 kHz.
class BarkMaskingAnalyzer {
  public:
    static constexpr int kMaxFftSize = 2048;
    static constexpr int kMaxBins = kMaxFftSize / 2 + 1;

    BarkMaskingAnalyzer() noexcept HBA_NONBLOCKING { prepare(48000.0); }

    void prepare(double sampleRate, double referenceSplDb = kDefaultReferenceSplDb) noexcept HBA_NONBLOCKING {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        referenceSplDb_ = std::isfinite(referenceSplDb) ? referenceSplDb : kDefaultReferenceSplDb;
        fftSize_ = sampleRate_ > 60000.0 ? 2048 : 1024;
        hopSize_ = fftSize_ / 4;
        mask_ = fftSize_ - 1;
        fft_.prepare(fftSize_);
        numBins_ = fft_.numBins();

        // Periodic Hann window and exact Parseval power scale:
        // sum(w^2) = 3/8 * N, so P[k] = alpha_k * |X[k]|^2 / (N * sum(w^2)) gives exact RMS power.
        double winEnergy = 0.0;
        const double invN = 1.0 / static_cast<double>(fftSize_);
        for (int i = 0; i < fftSize_; ++i) {
            const double w = 0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(i) * invN));
            window_[static_cast<std::size_t>(i)] = static_cast<float>(w);
            winEnergy += w * w;
        }
        parsevalScale_ = 1.0 / (static_cast<double>(fftSize_) * std::max(winEnergy, 1.0));

        // Precompute fractional bin-to-Bark overlap weights for exact Parseval conservation.
        binBand0_.fill(-1);
        binBand1_.fill(-1);
        binWeight0_.fill(0.0);
        binWeight1_.fill(0.0);

        const double df = sampleRate_ / static_cast<double>(fftSize_);
        for (int k = 1; k < numBins_; ++k) {
            const double lo = (static_cast<double>(k) - 0.5) * df;
            const double hi = (static_cast<double>(k) + 0.5) * df;
            const double width = std::max(hi - lo, 1.0e-9);
            int primaryBand = -1;
            double primaryWeight = 0.0;
            int secondaryBand = -1;
            double secondaryWeight = 0.0;

            for (int b = 0; b < kBarkCount; ++b) {
                const double e0 = kBarkEdgesHz[static_cast<std::size_t>(b)];
                const double e1 = kBarkEdgesHz[static_cast<std::size_t>(b + 1)];
                const double ov = std::min(hi, e1) - std::max(lo, e0);
                if (ov > 0.0) {
                    const double w = ov / width;
                    if (primaryBand < 0) {
                        primaryBand = b;
                        primaryWeight = w;
                    } else if (secondaryBand < 0) {
                        secondaryBand = b;
                        secondaryWeight = w;
                    }
                }
            }
            const auto idx = static_cast<std::size_t>(k);
            binBand0_[idx] = primaryBand;
            binWeight0_[idx] = primaryWeight;
            binBand1_[idx] = secondaryBand;
            binWeight1_[idx] = secondaryWeight;
        }

        spread_ = makeSpreadingMatrix();
        for (int b = 0; b < kBarkCount; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double athDbfs = terhardtAthDbfs(kBarkCentersHz[ub], referenceSplDb_);
            athPower_[ub] = std::pow(10.0, athDbfs * 0.1);
        }

        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        ringL_.fill(0.0f);
        ringR_.fill(0.0f);
        bandPower_.fill(0.0);
        bandDb_.fill(-180.0);
        maskPower_ = athPower_;
        for (int b = 0; b < kBarkCount; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            maskDb_[ub] = 10.0 * std::log10(std::max(maskPower_[ub], kMinPowerFloor));
        }
        tonality_ = 0.0;
        pos_ = 0;
        hopCounter_ = 0;
        frameCount_ = 0;
    }

    // Processes one stereo sample; returns true on hops when a new 24-band Bark frame is computed.
    bool processSample(float left, float right) noexcept HBA_NONBLOCKING {
        const auto p = static_cast<std::size_t>(pos_);
        ringL_[p] = std::isfinite(left) ? left : 0.0f;
        ringR_[p] = std::isfinite(right) ? right : 0.0f;
        pos_ = (pos_ + 1) & mask_;
        ++hopCounter_;

        if (hopCounter_ < hopSize_)
            return false;
        hopCounter_ = 0;

        for (int i = 0; i < fftSize_; ++i) {
            const auto idx = static_cast<std::size_t>((pos_ + i) & mask_);
            const float w = window_[static_cast<std::size_t>(i)];
            timeL_[static_cast<std::size_t>(i)] = ringL_[idx] * w;
            timeR_[static_cast<std::size_t>(i)] = ringR_[idx] * w;
        }
        analyzeWindowedStereo(timeL_.data(), timeR_.data());
        ++frameCount_;
        return true;
    }

    // Analyzes an already-allocated block of `fftSize()` unwindowed stereo samples directly.
    void analyzeFrame(const float* left, const float* right) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < fftSize_; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const float w = window_[ui];
            const float l = (left != nullptr && std::isfinite(left[i])) ? left[i] : 0.0f;
            const float r = (right != nullptr && std::isfinite(right[i])) ? right[i] : l;
            timeL_[ui] = l * w;
            timeR_[ui] = r * w;
        }
        analyzeWindowedStereo(timeL_.data(), timeR_.data());
        ++frameCount_;
    }

    int fftSize() const noexcept HBA_NONBLOCKING { return fftSize_; }
    int hopSize() const noexcept HBA_NONBLOCKING { return hopSize_; }
    double sampleRate() const noexcept HBA_NONBLOCKING { return sampleRate_; }
    std::uint64_t frameCount() const noexcept HBA_NONBLOCKING { return frameCount_; }
    double tonality() const noexcept HBA_NONBLOCKING { return tonality_; }

    const std::array<double, kBarkCount>& bandPower() const noexcept HBA_NONBLOCKING { return bandPower_; }
    const std::array<double, kBarkCount>& bandDb() const noexcept HBA_NONBLOCKING { return bandDb_; }
    const std::array<double, kBarkCount>& maskPower() const noexcept HBA_NONBLOCKING { return maskPower_; }
    const std::array<double, kBarkCount>& maskDb() const noexcept HBA_NONBLOCKING { return maskDb_; }
    const std::array<double, kBarkCount>& athPower() const noexcept HBA_NONBLOCKING { return athPower_; }

  private:
    void analyzeWindowedStereo(const float* winL, const float* winR) noexcept HBA_NONBLOCKING {
        fft_.forwardStereo(winL, winR, reL_.data(), imL_.data(), reR_.data(), imR_.data(), scratchRe_.data(),
                           scratchIm_.data());

        bandPower_.fill(0.0);

        double logSum = 0.0;
        double linSum = 0.0;
        int activeBins = 0;

        for (int k = 1; k < numBins_; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const double rl = static_cast<double>(reL_[uk]);
            const double il = static_cast<double>(imL_[uk]);
            const double rr = static_cast<double>(reR_[uk]);
            const double ir = static_cast<double>(imR_[uk]);
            const double oneSided = (k == numBins_ - 1) ? 1.0 : 2.0;
            // Average stereo RMS power per bin: 0.5 * (|L|^2 + |R|^2).
            const double binPower = 0.5 * oneSided * parsevalScale_ * (rl * rl + il * il + rr * rr + ir * ir);

            const int b0 = binBand0_[uk];
            if (b0 >= 0)
                bandPower_[static_cast<std::size_t>(b0)] += binPower * binWeight0_[uk];
            const int b1 = binBand1_[uk];
            if (b1 >= 0)
                bandPower_[static_cast<std::size_t>(b1)] += binPower * binWeight1_[uk];

            if (b0 >= 0) {
                const double pSafe = std::max(binPower, 1.0e-20);
                logSum += std::log(pSafe);
                linSum += pSafe;
                ++activeBins;
            }
        }

        // Johnston (1988) Spectral Flatness Measure -> tonality index in [0, 1].
        if (activeBins > 0 && linSum > 1.0e-15) {
            const double invM = 1.0 / static_cast<double>(activeBins);
            const double geomMean = std::exp(logSum * invM);
            const double arithMean = linSum * invM;
            const double sfmDb = 10.0 * std::log10(std::max(geomMean / std::max(arithMean, 1.0e-30), 1.0e-12));
            tonality_ = std::clamp(sfmDb / -60.0, 0.0, 1.0);
        } else {
            tonality_ = 0.0;
        }

        computeBarkMasking(bandPower_, tonality_, spread_, athPower_, maskPower_);

        for (int b = 0; b < kBarkCount; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            bandDb_[ub] = 10.0 * std::log10(std::max(bandPower_[ub], kMinPowerFloor));
            maskDb_[ub] = 10.0 * std::log10(std::max(maskPower_[ub], kMinPowerFloor));
        }
    }

    RealFft<kMaxFftSize> fft_{};
    double sampleRate_ = 48000.0;
    double referenceSplDb_ = kDefaultReferenceSplDb;
    int fftSize_ = 1024;
    int hopSize_ = 256;
    int mask_ = 1023;
    int numBins_ = 513;
    double parsevalScale_ = 1.0;

    int pos_ = 0;
    int hopCounter_ = 0;
    std::uint64_t frameCount_ = 0;
    double tonality_ = 0.0;

    std::array<float, kMaxFftSize> window_{};
    std::array<float, kMaxFftSize> ringL_{};
    std::array<float, kMaxFftSize> ringR_{};
    std::array<float, kMaxFftSize> timeL_{};
    std::array<float, kMaxFftSize> timeR_{};
    std::array<float, kMaxFftSize> scratchRe_{};
    std::array<float, kMaxFftSize> scratchIm_{};

    std::array<float, kMaxBins> reL_{};
    std::array<float, kMaxBins> imL_{};
    std::array<float, kMaxBins> reR_{};
    std::array<float, kMaxBins> imR_{};

    std::array<int, kMaxBins> binBand0_{};
    std::array<int, kMaxBins> binBand1_{};
    std::array<double, kMaxBins> binWeight0_{};
    std::array<double, kMaxBins> binWeight1_{};

    std::array<std::array<double, kBarkCount>, kBarkCount> spread_{};
    std::array<double, kBarkCount> athPower_{};
    std::array<double, kBarkCount> bandPower_{};
    std::array<double, kBarkCount> bandDb_{};
    std::array<double, kBarkCount> maskPower_{};
    std::array<double, kBarkCount> maskDb_{};
};

// Offline psychoacoustic distortion / IMD evaluation comparing processed audio against a clean reference.
struct BarkDistortionReport {
    double totalDistortionPower = 0.0;
    double audibleDistortionPower = 0.0; // sum_b max(0, D_b - T_b) averaged across frames
    double totalDistortionDb = -180.0;
    double audibleDistortionDb = -180.0;
    double meanNmrDb = -180.0; // mean Noise-to-Mask Ratio (dB); <= 0 dB means fully masked
    double maxNmrDb = -180.0;
    double maskedFraction = 1.0; // fraction of distortion power strictly beneath the masking floor
    std::array<double, kBarkCount> bandNmrDb{};
};

// Measures total and above-masking-threshold (audible) nonlinear distortion of `proc` relative to `ref`.
// Automatically computes the least-squares linear gain projection `g = <proc, ref> / <ref, ref>`
// so pure level differences are excluded and only nonlinear distortion/IMD residuals are measured.
inline BarkDistortionReport measureAudibleDistortion(const float* refL, const float* refR, const float* procL,
                                                     const float* procR, int numSamples, double sampleRate,
                                                     double referenceSplDb = kDefaultReferenceSplDb) {
    BarkDistortionReport report{};
    report.bandNmrDb.fill(-180.0);
    if (refL == nullptr || procL == nullptr || numSamples <= 0)
        return report;

    const float* rR = refR != nullptr ? refR : refL;
    const float* pR = procR != nullptr ? procR : procL;

    // Project `proc` onto `ref` so pure linear scaling is removed from the error residual.
    double dot = 0.0;
    double refSq = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        const double rl = static_cast<double>(refL[i]);
        const double rr = static_cast<double>(rR[i]);
        const double pl = static_cast<double>(procL[i]);
        const double pr = static_cast<double>(pR[i]);
        dot += pl * rl + pr * rr;
        refSq += rl * rl + rr * rr;
    }
    const double projGain = refSq > 1.0e-18 ? dot / refSq : 1.0;

    BarkMaskingAnalyzer refAna;
    BarkMaskingAnalyzer errAna;
    refAna.prepare(sampleRate, referenceSplDb);
    errAna.prepare(sampleRate, referenceSplDb);

    const int n = refAna.fftSize();
    const int hop = refAna.hopSize();
    if (numSamples < n)
        return report;

    std::array<float, BarkMaskingAnalyzer::kMaxFftSize> errBufL{};
    std::array<float, BarkMaskingAnalyzer::kMaxFftSize> errBufR{};
    std::array<double, kBarkCount> bandDistSum{};
    std::array<double, kBarkCount> bandMaskSum{};

    int frames = 0;
    double totalDistSum = 0.0;
    double audibleDistSum = 0.0;

    for (int start = 0; start + n <= numSamples; start += hop) {
        refAna.analyzeFrame(refL + start, rR + start);
        for (int i = 0; i < n; ++i) {
            errBufL[static_cast<std::size_t>(i)] = static_cast<float>(static_cast<double>(procL[start + i]) -
                                                                      projGain * static_cast<double>(refL[start + i]));
            errBufR[static_cast<std::size_t>(i)] =
                static_cast<float>(static_cast<double>(pR[start + i]) - projGain * static_cast<double>(rR[start + i]));
        }
        errAna.analyzeFrame(errBufL.data(), errBufR.data());

        // Scale the masking threshold by projGain^2 so it matches the playback level of `proc`.
        const double gainSq = projGain * projGain;
        const auto& maskRef = refAna.maskPower();
        const auto& ath = refAna.athPower();
        const auto& dist = errAna.bandPower();

        for (int b = 0; b < kBarkCount; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const double thresh = std::max(maskRef[ub] * gainSq, ath[ub]);
            const double dPow = dist[ub];
            totalDistSum += dPow;
            audibleDistSum += std::max(0.0, dPow - thresh);
            bandDistSum[ub] += dPow;
            bandMaskSum[ub] += thresh;
        }
        ++frames;
    }

    if (frames <= 0)
        return report;

    const double invF = 1.0 / static_cast<double>(frames);
    report.totalDistortionPower = totalDistSum * invF;
    report.audibleDistortionPower = audibleDistSum * invF;
    report.totalDistortionDb = 10.0 * std::log10(std::max(report.totalDistortionPower, kMinPowerFloor));
    report.audibleDistortionDb = 10.0 * std::log10(std::max(report.audibleDistortionPower, kMinPowerFloor));
    report.maskedFraction =
        report.totalDistortionPower > kMinPowerFloor
            ? std::clamp(1.0 - report.audibleDistortionPower / report.totalDistortionPower, 0.0, 1.0)
            : 1.0;

    double nmrLinearSum = 0.0;
    double maxNmr = -180.0;
    for (int b = 0; b < kBarkCount; ++b) {
        const auto ub = static_cast<std::size_t>(b);
        const double ratio = bandDistSum[ub] / std::max(bandMaskSum[ub], kMinPowerFloor);
        const double nmrDb = 10.0 * std::log10(std::max(ratio, 1.0e-18));
        report.bandNmrDb[ub] = nmrDb;
        nmrLinearSum += ratio;
        maxNmr = std::max(maxNmr, nmrDb);
    }
    report.meanNmrDb = 10.0 * std::log10(std::max(nmrLinearSum / static_cast<double>(kBarkCount), 1.0e-18));
    report.maxNmrDb = maxNmr;
    return report;
}

// Sample-rate-invariant ITU-R BS.1770-4 / EBU R128 K-weighted stereo loudness and PLR meter.
// Computes Momentary (400 ms), Short-Term (3 s), two-stage gated Integrated LUFS (-70 LKFS absolute
// + -10 LU relative gate via fixed 0.1 dB histogram), Peak (dBFS), and PLR (dB).
// Strictly zero-allocation and [[clang::nonblocking]] on every method.
class LoudnessMeter {
  public:
    static constexpr int kShortTermBlocks = 30; // 30 x 100 ms = 3.0 s
    static constexpr int kMomentaryBlocks = 4;  // 4 x 100 ms = 400 ms
    static constexpr int kHistBins = 800;       // -70.0 .. +10.0 LUFS at 0.1 dB resolution
    static constexpr double kHistMinLufs = -70.0;
    static constexpr double kHistStepDb = 0.1;
    static constexpr double kBs1770Offset = -0.691;

    LoudnessMeter() noexcept HBA_NONBLOCKING { prepare(48000.0); }

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        subBlockSamples_ = std::max(1, static_cast<int>(std::lround(0.100 * sampleRate_)));

        // Stage 1: ITU-R BS.1770-4 pre-filter high-shelf (+3.9998 dB, f0 = 1681.974 Hz, Q = 0.707175).
        {
            constexpr double f0 = 1681.974450955533;
            constexpr double gainDb = 3.999843853973347;
            constexpr double q = 0.7071752369554196;
            const double k = std::tan(kPi * std::min(f0, 0.45 * sampleRate_) / sampleRate_);
            const double vh = std::pow(10.0, gainDb / 20.0);
            const double vb = std::pow(vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;
            const double invA0 = 1.0 / a0;
            s1_.b0 = (vh + vb * k / q + k * k) * invA0;
            s1_.b1 = 2.0 * (k * k - vh) * invA0;
            s1_.b2 = (vh - vb * k / q + k * k) * invA0;
            s1_.a1 = 2.0 * (k * k - 1.0) * invA0;
            s1_.a2 = (1.0 - k / q + k * k) * invA0;
        }

        // Stage 2: ITU-R BS.1770-4 RLB 2nd-order high-pass (f0 = 38.1355 Hz, Q = 0.500327).
        // Normalized to match Table 2 at 48 kHz exactly (b0 = 1.0 at 48 kHz) while keeping
        // 997 Hz calibration invariant (< 0.006 dB) across 44.1 .. 192 kHz.
        {
            constexpr double f0 = 38.13547087602444;
            constexpr double q = 0.5003270373238773;
            constexpr double kRef48kA0 = 1.0049948850516655;
            const double k = std::tan(kPi * std::min(f0, 0.45 * sampleRate_) / sampleRate_);
            const double a0 = 1.0 + k / q + k * k;
            const double invA0 = 1.0 / a0;
            const double bScale = kRef48kA0 * invA0;
            s2_.b0 = bScale;
            s2_.b1 = -2.0 * bScale;
            s2_.b2 = bScale;
            s2_.a1 = 2.0 * (k * k - 1.0) * invA0;
            s2_.a2 = (1.0 - k / q + k * k) * invA0;
        }

        for (int b = 0; b < kHistBins; ++b) {
            const double lufs = kHistMinLufs + (static_cast<double>(b) + 0.5) * kHistStepDb;
            binPower_[static_cast<std::size_t>(b)] = std::pow(10.0, (lufs - kBs1770Offset) * 0.1);
        }

        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& st : kState1_)
            st = {};
        for (auto& st : kState2_)
            st = {};
        subEnergy_.fill(0.0);
        subPeak_.fill(0.0);
        subRawEnergy_.fill(0.0);
        hist_.fill(0);
        blockPos_ = 0;
        blocksFilled_ = 0;
        accumEnergy_ = 0.0;
        accumRawEnergy_ = 0.0;
        accumPeak_ = 0.0;
        accumCount_ = 0;
        momentaryLufs_ = kMinLufs;
        shortTermLufs_ = kMinLufs;
        integratedLufs_ = kMinLufs;
        peakDbfs_ = kMinLufs;
        shortTermPeakDbfs_ = kMinLufs;
        plrDb_ = 0.0;
        crestDb_ = 0.0;
    }

    void processSample(double left, double right) noexcept HBA_NONBLOCKING {
        const double l = std::isfinite(left) ? left : 0.0;
        const double r = std::isfinite(right) ? right : 0.0;

        const double kl = biquadStep(s2_, kState2_[0], biquadStep(s1_, kState1_[0], l));
        const double kr = biquadStep(s2_, kState2_[1], biquadStep(s1_, kState1_[1], r));

        accumEnergy_ += kl * kl + kr * kr;
        accumRawEnergy_ += 0.5 * (l * l + r * r);
        const double pk = std::max(std::abs(l), std::abs(r));
        accumPeak_ = std::max(accumPeak_, pk);
        ++accumCount_;

        if (accumCount_ >= subBlockSamples_)
            commitSubBlock();
    }

    double momentaryLufs() const noexcept HBA_NONBLOCKING { return momentaryLufs_; }
    double shortTermLufs() const noexcept HBA_NONBLOCKING { return shortTermLufs_; }
    double integratedLufs() const noexcept HBA_NONBLOCKING { return integratedLufs_; }
    double peakDbfs() const noexcept HBA_NONBLOCKING { return peakDbfs_; }
    double shortTermPeakDbfs() const noexcept HBA_NONBLOCKING { return shortTermPeakDbfs_; }
    double plrDb() const noexcept HBA_NONBLOCKING { return plrDb_; }
    double crestDb() const noexcept HBA_NONBLOCKING { return crestDb_; }

    // Offline helper measuring exact BS.1770-4 gated Integrated LUFS of a stereo (or mono) buffer.
    static double measureIntegratedLufs(const float* left, const float* right, int numSamples,
                                        double sampleRate) noexcept HBA_NONBLOCKING {
        if (left == nullptr || numSamples <= 0)
            return kMinLufs;
        const float* r = right != nullptr ? right : left;
        LoudnessMeter meter;
        meter.prepare(sampleRate);
        for (int i = 0; i < numSamples; ++i)
            meter.processSample(static_cast<double>(left[i]), static_cast<double>(r[i]));
        if (meter.integratedLufs() > kMinLufs + 1.0)
            return meter.integratedLufs();
        return meter.momentaryLufs();
    }

  private:
    struct BiquadCoefs {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    };
    struct BiquadState {
        double z1 = 0.0, z2 = 0.0;
    };

    static double biquadStep(const BiquadCoefs& c, BiquadState& st, double x) noexcept HBA_NONBLOCKING {
        const double y = c.b0 * x + st.z1;
        st.z1 = c.b1 * x - c.a1 * y + st.z2;
        st.z2 = c.b2 * x - c.a2 * y;
        return y;
    }

    static double energyToLufs(double meanStereoPower) noexcept HBA_NONBLOCKING {
        if (meanStereoPower <= 1.0e-12)
            return kMinLufs;
        return std::max(kMinLufs, kBs1770Offset + 10.0 * std::log10(meanStereoPower));
    }

    void commitSubBlock() noexcept HBA_NONBLOCKING {
        const double invN = 1.0 / static_cast<double>(std::max(accumCount_, 1));
        const auto pos = static_cast<std::size_t>(blockPos_);
        subEnergy_[pos] = accumEnergy_ * invN;
        subRawEnergy_[pos] = accumRawEnergy_ * invN;
        subPeak_[pos] = accumPeak_;

        blockPos_ = (blockPos_ + 1) % kShortTermBlocks;
        if (blocksFilled_ < kShortTermBlocks)
            ++blocksFilled_;

        accumEnergy_ = 0.0;
        accumRawEnergy_ = 0.0;
        accumPeak_ = 0.0;
        accumCount_ = 0;

        // Momentary (400 ms = 4 x 100 ms blocks).
        const int momCount = std::min(blocksFilled_, kMomentaryBlocks);
        double momSum = 0.0;
        double momRawSum = 0.0;
        double momPeak = 0.0;
        for (int i = 0; i < momCount; ++i) {
            const int idx = (blockPos_ - 1 - i + kShortTermBlocks) % kShortTermBlocks;
            const auto ui = static_cast<std::size_t>(idx);
            momSum += subEnergy_[ui];
            momRawSum += subRawEnergy_[ui];
            momPeak = std::max(momPeak, subPeak_[ui]);
        }
        const double momMean = momCount > 0 ? momSum / static_cast<double>(momCount) : 0.0;
        const double momRawMean = momCount > 0 ? momRawSum / static_cast<double>(momCount) : 0.0;
        momentaryLufs_ = energyToLufs(momMean);
        peakDbfs_ = momPeak > 1.0e-6 ? gainToDb(momPeak) : kMinLufs;
        const double momRmsDb = momRawMean > 1.0e-12 ? 10.0 * std::log10(momRawMean) : kMinLufs;
        crestDb_ = (momPeak > 1.0e-6 && momRawMean > 1.0e-12) ? std::max(0.0, peakDbfs_ - momRmsDb) : 0.0;

        // Short-Term (3.0 s = 30 x 100 ms blocks).
        double stSum = 0.0;
        double stPeak = 0.0;
        for (int i = 0; i < blocksFilled_; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            stSum += subEnergy_[ui];
            stPeak = std::max(stPeak, subPeak_[ui]);
        }
        const double stMean = blocksFilled_ > 0 ? stSum / static_cast<double>(blocksFilled_) : 0.0;
        shortTermLufs_ = energyToLufs(stMean);
        shortTermPeakDbfs_ = stPeak > 1.0e-6 ? gainToDb(stPeak) : kMinLufs;
        plrDb_ = (stPeak > 1.0e-6 && shortTermLufs_ > -90.0) ? std::max(0.0, shortTermPeakDbfs_ - shortTermLufs_) : 0.0;

        // Integrated LUFS: add full 400 ms block to histogram once 4 sub-blocks are filled.
        if (blocksFilled_ >= kMomentaryBlocks && momentaryLufs_ > kHistMinLufs) {
            const int bin = std::clamp(static_cast<int>(std::floor((momentaryLufs_ - kHistMinLufs) / kHistStepDb)), 0,
                                       kHistBins - 1);
            ++hist_[static_cast<std::size_t>(bin)];
            recomputeIntegrated();
        }
    }

    void recomputeIntegrated() noexcept HBA_NONBLOCKING {
        // Pass 1: mean loudness of all blocks above absolute gate (-70 LKFS).
        double sum1 = 0.0;
        std::uint64_t count1 = 0;
        for (int b = 0; b < kHistBins; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const std::uint32_t c = hist_[ub];
            if (c == 0)
                continue;
            sum1 += binPower_[ub] * static_cast<double>(c);
            count1 += c;
        }
        if (count1 == 0) {
            integratedLufs_ = kMinLufs;
            return;
        }
        const double ungatedLufs = energyToLufs(sum1 / static_cast<double>(count1));
        const double relGateLufs = ungatedLufs - 10.0;

        // Pass 2: mean loudness of all blocks above relative gate (ungated - 10 LU).
        double sum2 = 0.0;
        std::uint64_t count2 = 0;
        for (int b = 0; b < kHistBins; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            const std::uint32_t c = hist_[ub];
            if (c == 0)
                continue;
            const double lufs = kHistMinLufs + (static_cast<double>(b) + 0.5) * kHistStepDb;
            if (lufs <= relGateLufs)
                continue;
            sum2 += binPower_[ub] * static_cast<double>(c);
            count2 += c;
        }
        integratedLufs_ = count2 > 0 ? energyToLufs(sum2 / static_cast<double>(count2)) : ungatedLufs;
    }

    double sampleRate_ = 48000.0;
    int subBlockSamples_ = 4800;

    BiquadCoefs s1_{};
    BiquadCoefs s2_{};
    std::array<BiquadState, 2> kState1_{};
    std::array<BiquadState, 2> kState2_{};

    std::array<double, kShortTermBlocks> subEnergy_{};
    std::array<double, kShortTermBlocks> subRawEnergy_{};
    std::array<double, kShortTermBlocks> subPeak_{};
    std::array<std::uint32_t, kHistBins> hist_{};
    std::array<double, kHistBins> binPower_{};

    int blockPos_ = 0;
    int blocksFilled_ = 0;
    double accumEnergy_ = 0.0;
    double accumRawEnergy_ = 0.0;
    double accumPeak_ = 0.0;
    int accumCount_ = 0;

    double momentaryLufs_ = kMinLufs;
    double shortTermLufs_ = kMinLufs;
    double integratedLufs_ = kMinLufs;
    double peakDbfs_ = kMinLufs;
    double shortTermPeakDbfs_ = kMinLufs;
    double plrDb_ = 0.0;
    double crestDb_ = 0.0;
};

} // namespace hba::dsp
