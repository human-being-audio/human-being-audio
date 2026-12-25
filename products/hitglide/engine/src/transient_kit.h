// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Pre-rendered, RMS-calibrated 6-timbre studio transient library (prepared off the audio thread).
// Spans neuro/jungle, tech-house/dub, IDM, hip-hop, Memphis phonk, and synthwave/dreamwave.
#pragma once

#include "rc/params.h"
#include "rc/sample.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace rc {

class TransientKit {
  public:
    static constexpr int kHitCount = 6;
    static constexpr double kDurationSec = 0.24;

    void prepare(double sampleRate) {
        sampleRate_ = std::max(sampleRate, 8000.0);
        length_ = std::max(256, static_cast<int>(std::llround(kDurationSec * sampleRate_)));
        for (int h = 0; h < kHitCount; ++h) {
            hits_[static_cast<std::size_t>(h)].assign(static_cast<std::size_t>(length_) * 2u, 0.0f);
            synthesise(static_cast<KitHit>(h), hits_[static_cast<std::size_t>(h)]);
            calibrate(hits_[static_cast<std::size_t>(h)], refRms_[static_cast<std::size_t>(h)],
                      wave_[static_cast<std::size_t>(h)], imprint_[static_cast<std::size_t>(h)]);
        }
    }

    int length() const noexcept HBA_NONBLOCKING { return length_; }

    double refRms(int hitIndex) const noexcept HBA_NONBLOCKING {
        const auto idx = static_cast<std::size_t>(std::clamp(hitIndex, 0, kHitCount - 1));
        return refRms_[idx];
    }

    const std::array<float, TelemetrySnapshot::kWaveBins>& wavePreview(int hitIndex) const noexcept HBA_NONBLOCKING {
        const auto idx = static_cast<std::size_t>(std::clamp(hitIndex, 0, kHitCount - 1));
        return wave_[idx];
    }

    const std::array<float, 8>& imprint(int hitIndex) const noexcept HBA_NONBLOCKING {
        const auto idx = static_cast<std::size_t>(std::clamp(hitIndex, 0, kHitCount - 1));
        return imprint_[idx];
    }

    // Sub-sample Catmull-Rom cubic Hermite lookup (zero-allocation, [[clang::nonblocking]]).
    void readHermite(int hitIndex, double pos, double& outL, double& outR) const noexcept HBA_NONBLOCKING {
        const auto idx = static_cast<std::size_t>(std::clamp(hitIndex, 0, kHitCount - 1));
        const auto& buf = hits_[idx];
        if (length_ < 4 || pos < 0.0 || pos >= static_cast<double>(length_ - 1)) {
            outL = 0.0;
            outR = 0.0;
            return;
        }
        const int i1 = static_cast<int>(pos);
        const double t = pos - static_cast<double>(i1);
        const int i0 = std::max(0, i1 - 1);
        const int i2 = std::min(length_ - 1, i1 + 1);
        const int i3 = std::min(length_ - 1, i1 + 2);

        const auto hermite = [t](double y0, double y1, double y2, double y3) noexcept HBA_NONBLOCKING {
            const double c0 = y1;
            const double c1 = 0.5 * (y2 - y0);
            const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
            const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + c0;
        };

        outL = hermite(buf[static_cast<std::size_t>(i0) * 2u], buf[static_cast<std::size_t>(i1) * 2u],
                       buf[static_cast<std::size_t>(i2) * 2u], buf[static_cast<std::size_t>(i3) * 2u]);
        outR = hermite(buf[static_cast<std::size_t>(i0) * 2u + 1u], buf[static_cast<std::size_t>(i1) * 2u + 1u],
                       buf[static_cast<std::size_t>(i2) * 2u + 1u], buf[static_cast<std::size_t>(i3) * 2u + 1u]);
    }

  private:
    void synthesise(KitHit hit, std::vector<float>& stereo) const {
        constexpr double kTwoPi = 6.28318530717958647692;
        hba::dsp::XorShift32 rngL(0x52C01101u + static_cast<std::uint32_t>(hit) * 97u);
        hba::dsp::XorShift32 rngR(0x8A71F309u + static_cast<std::uint32_t>(hit) * 131u);
        const double noise = hba::dsp::noiseRateScale(sampleRate_);

        hba::dsp::BiquadState bpL{}, bpR{}, hpL{}, hpR{};
        const auto snareBp = hba::dsp::BiquadCoefs::bandpass(std::min(2650.0, 0.35 * sampleRate_), 0.85, sampleRate_);
        const auto hatHp = hba::dsp::BiquadCoefs::highpass(std::min(6200.0, 0.40 * sampleRate_), 0.78, sampleRate_);
        const auto clapBp = hba::dsp::BiquadCoefs::bandpass(std::min(1320.0, 0.35 * sampleRate_), 1.15, sampleRate_);
        const auto cowBp = hba::dsp::BiquadCoefs::bandpass(std::min(880.0, 0.35 * sampleRate_), 1.65, sampleRate_);

        double ph1 = 0.0, ph2 = 0.0, ph3 = 0.0;
        std::array<double, 6> hatPh{};
        constexpr std::array<double, 6> kHatHz{205.3, 304.4, 369.6, 522.7, 540.0, 800.0};

        for (int i = 0; i < length_; ++i) {
            const double t = static_cast<double>(i) / sampleRate_;
            const double atk = std::min(1.0, t / 0.0006);
            const double tailFade = (i > length_ - 256) ? static_cast<double>(length_ - 1 - i) / 256.0 : 1.0;
            double l = 0.0;
            double r = 0.0;

            switch (hit) {
            case KitHit::snare: {
                // Tight neuro/jungle snare: pitched shell + snappy click + crisp stereo wire burst.
                const double bodyHz = 152.0 + 135.0 * std::exp(-t * 48.0);
                ph1 += kTwoPi * bodyHz / sampleRate_;
                const double body = std::sin(ph1) * std::exp(-t * 21.0) * 0.72;
                const double crack = std::sin(ph1 * 3.1) * std::exp(-t * 140.0) * 0.45;
                const double nL = bpL.process(snareBp, rngL.nextBipolar() * noise) * std::exp(-t * 16.5) * 0.78;
                const double nR = bpR.process(snareBp, rngR.nextBipolar() * noise) * std::exp(-t * 16.5) * 0.78;
                l = body + crack + nL;
                r = body + crack + nR;
                break;
            }
            case KitHit::rim: {
                // Woody tech-house/dub rimshot: crisp dual-mode click + tight woody resonance.
                ph1 += kTwoPi * 448.0 / sampleRate_;
                ph2 += kTwoPi * 1690.0 / sampleRate_;
                ph3 += kTwoPi * 3140.0 / sampleRate_;
                const double m1 = std::sin(ph1) * std::exp(-t * 36.0) * 0.70;
                const double m2 = std::sin(ph2) * std::exp(-t * 78.0) * 0.58;
                const double m3 = std::sin(ph3) * std::exp(-t * 165.0) * 0.35;
                const double nL = rngL.nextBipolar() * noise * std::exp(-t * 180.0) * 0.30;
                const double nR = rngR.nextBipolar() * noise * std::exp(-t * 180.0) * 0.30;
                l = m1 + m2 + m3 + nL;
                r = m1 + m2 * 0.96 + m3 * 1.04 + nR;
                break;
            }
            case KitHit::hat: {
                // Classic 909/IDM metallic hi-hat cluster.
                double sumL = 0.0;
                double sumR = 0.0;
                for (std::size_t k = 0; k < hatPh.size(); ++k) {
                    hatPh[k] += kTwoPi * (kHatHz[k] * 1.72) / sampleRate_;
                    const double sq = std::sin(hatPh[k]) >= 0.0 ? 1.0 : -1.0;
                    sumL += sq * ((k & 1u) == 0u ? 1.0 : 0.82);
                    sumR += sq * ((k & 1u) == 0u ? 0.82 : 1.0);
                }
                const double env = std::exp(-t * 32.0);
                const double sL = hpL.process(hatHp, sumL * 0.16 + rngL.nextBipolar() * noise * 0.45);
                const double sR = hpR.process(hatHp, sumR * 0.16 + rngR.nextBipolar() * noise * 0.45);
                l = sL * env;
                r = sR * env;
                break;
            }
            case KitHit::clap: {
                // Multi-slap hip-hop/house handclap: 4 micro-bursts + resonant mid-band tail.
                double bursts = 0.0;
                constexpr std::array<double, 4> kSlapT{0.0, 0.010, 0.020, 0.031};
                for (double st : kSlapT) {
                    if (t >= st)
                        bursts += std::exp(-(t - st) * 195.0);
                }
                const double tail = (t >= 0.030) ? std::exp(-(t - 0.030) * 14.0) * 0.85 : 0.0;
                const double env = std::min(1.5, bursts * 0.72 + tail);
                l = bpL.process(clapBp, rngL.nextBipolar() * noise) * env;
                r = bpR.process(clapBp, rngR.nextBipolar() * noise) * env;
                break;
            }
            case KitHit::cowbell: {
                // Memphis phonk 808 cowbell: 540 Hz + 800 Hz metallic partials through resonant bandpass.
                ph1 += kTwoPi * 540.0 / sampleRate_;
                ph2 += kTwoPi * 800.0 / sampleRate_;
                const double sq1 = std::tanh(3.5 * std::sin(ph1));
                const double sq2 = std::tanh(3.5 * std::sin(ph2));
                const double env = 0.65 * std::exp(-t * 14.5) + 0.45 * std::exp(-t * 95.0);
                const double rawL = (sq1 + 0.88 * sq2) * env;
                const double rawR = (0.94 * sq1 + 0.92 * sq2) * env;
                l = bpL.process(cowBp, rawL);
                r = bpR.process(cowBp, rawR);
                break;
            }
            case KitHit::bell: {
                // Glassy synthwave/dreamwave FM mallet: warm fundamental + 2.76 shimmer ratio.
                ph1 += kTwoPi * 440.0 / sampleRate_;
                ph2 += kTwoPi * (440.0 * 2.756) / sampleRate_;
                ph3 += kTwoPi * (440.0 * 1.0035) / sampleRate_;
                const double idx = 2.1 * std::exp(-t * 28.0);
                const double env = std::exp(-t * 11.5);
                const double mod = idx * std::sin(ph2);
                l = (std::sin(ph1 + mod) + 0.25 * std::sin(ph2) * std::exp(-t * 32.0)) * env;
                r = (std::sin(ph3 + mod * 0.92) + 0.25 * std::sin(ph2 * 1.002) * std::exp(-t * 32.0)) * env;
                break;
            }
            }

            const double g = atk * std::max(0.0, tailFade);
            stereo[static_cast<std::size_t>(i) * 2u] = static_cast<float>(l * g);
            stereo[static_cast<std::size_t>(i) * 2u + 1u] = static_cast<float>(r * g);
        }
    }

    void calibrate(std::vector<float>& stereo, double& outRefRms,
                   std::array<float, TelemetrySnapshot::kWaveBins>& outWave, std::array<float, 8>& outImprint) const {
        const int refN = std::min(length_, std::max(64, static_cast<int>(0.060 * sampleRate_)));
        double sumSq = 0.0;
        for (int i = 0; i < refN; ++i) {
            const double l = stereo[static_cast<std::size_t>(i) * 2u];
            const double r = stereo[static_cast<std::size_t>(i) * 2u + 1u];
            sumSq += 0.5 * (l * l + r * r);
        }
        const double rms = std::sqrt(sumSq / static_cast<double>(refN));
        constexpr double kTargetRms = 0.20; // -14 dBFS over first 60 ms
        const double scale = rms > 1.0e-6 ? (kTargetRms / rms) : 1.0;
        for (float& s : stereo)
            s = static_cast<float>(std::clamp(static_cast<double>(s) * scale, -0.98, 0.98));

        outRefRms = kTargetRms;
        for (int b = 0; b < TelemetrySnapshot::kWaveBins; ++b) {
            const int i0 = (b * length_) / TelemetrySnapshot::kWaveBins;
            const int i1 = std::max(i0 + 1, ((b + 1) * length_) / TelemetrySnapshot::kWaveBins);
            float peak = 0.0f;
            for (int i = i0; i < i1 && i < length_; ++i) {
                const float m = 0.5f * (std::abs(stereo[static_cast<std::size_t>(i) * 2u]) +
                                        std::abs(stereo[static_cast<std::size_t>(i) * 2u + 1u]));
                peak = std::max(peak, m);
            }
            outWave[static_cast<std::size_t>(b)] = std::clamp(peak, 0.0f, 1.0f);
        }

        // De-interleave first 64 ms to compute exact 8-band spectral imprint off the audio thread.
        std::vector<float> tmpL(static_cast<std::size_t>(refN));
        std::vector<float> tmpR(static_cast<std::size_t>(refN));
        for (int i = 0; i < refN; ++i) {
            tmpL[static_cast<std::size_t>(i)] = stereo[static_cast<std::size_t>(i) * 2u];
            tmpR[static_cast<std::size_t>(i)] = stereo[static_cast<std::size_t>(i) * 2u + 1u];
        }
        computeSpectralImprint(tmpL.data(), tmpR.data(), refN, ImprintCoefs::make(sampleRate_), sampleRate_,
                               outImprint);
    }

    double sampleRate_ = 48000.0;
    int length_ = 11520;
    std::array<std::vector<float>, kHitCount> hits_{};
    std::array<double, kHitCount> refRms_{};
    std::array<std::array<float, TelemetrySnapshot::kWaveBins>, kHitCount> wave_{};
    std::array<std::array<float, 8>, kHitCount> imprint_{};
};

} // namespace rc
