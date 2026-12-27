// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Spatial Acoustic Chamber: Stereo Early-Reflection Micro-Room + 4-Line Hadamard Glide/Pitch-Shift Diffusion Tank.
// Sample-rate-sized prepare() buffers, O(1) mute scrub so re-enabling never bursts stale tails, strictly passive.
#pragma once

#include <hba/dsp/last_value.h>
#include <hba/dsp/nonblocking.h>
#include "vt/resonator_law.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace vt {

class AcousticChamber {
  public:
    // The seconds the tank takes to fall 60 dB at the pitch it holds longest, with nothing damped or glided away.
    static double decaySeconds(double size01, double decay01) noexcept HBA_NONBLOCKING {
        // The longest line, and its diffuser at a pitch it rings at, where it holds the sound (1 + g) / (1 - g) times
        // its own length.
        const double passMs = kTankMs.back() * sizeScale(std::clamp(size01, 0.0, 1.0)) +
                              kDiffMs.back() * (1.0 + kDiffGain) / (1.0 - kDiffGain);
        // The last sound in goes round once before it loses anything.
        const double passes = 1.0 - 3.0 * std::numbers::ln10 / std::log(feedback(decay01));
        return passes * passMs * 0.001;
    }

    void prepare(double sampleRate) {
        sr_ = std::max(8000.0, sampleRate);

        // Early-reflection stereo ring buffer (up to 64 ms at 192 kHz -> next power of 2 = 16384).
        roomSize_ = nextPow2(static_cast<int>(std::ceil(0.064 * sr_)) + 16);
        roomMask_ = roomSize_ - 1;
        roomL_.assign(static_cast<std::size_t>(roomSize_), 0.0f);
        roomR_.assign(static_cast<std::size_t>(roomSize_), 0.0f);

        // 4-line Hadamard FDN tank rings (up to 140 ms per line at 192 kHz -> 32768).
        tankSize_ = nextPow2(static_cast<int>(std::ceil(0.145 * sr_)) + 64);
        tankMask_ = tankSize_ - 1;
        for (int i = 0; i < 4; ++i)
            tankBuf_[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(tankSize_), 0.0f);

        // 4 modulated allpass diffuser rings (up to 28 ms at 192 kHz -> 8192).
        diffSize_ = nextPow2(static_cast<int>(std::ceil(0.028 * sr_)) + 32);
        diffMask_ = diffSize_ - 1;
        for (int i = 0; i < 4; ++i)
            diffBuf_[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(diffSize_), 0.0f);

        // Dual-tap Hann-windowed Glide pitch shifter stereo rings (up to 70 ms at 192 kHz -> 16384).
        shiftSize_ = nextPow2(static_cast<int>(std::ceil(0.072 * sr_)) + 64);
        shiftMask_ = shiftSize_ - 1;
        shiftBufL_.assign(static_cast<std::size_t>(shiftSize_), 0.0f);
        shiftBufR_.assign(static_cast<std::size_t>(shiftSize_), 0.0f);

        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < roomL_.size(); ++i) {
            roomL_[i] = 0.0f;
            roomR_[i] = 0.0f;
        }
        for (int c = 0; c < 4; ++c) {
            auto& tb = tankBuf_[static_cast<std::size_t>(c)];
            for (std::size_t i = 0; i < tb.size(); ++i)
                tb[i] = 0.0f;
            auto& db = diffBuf_[static_cast<std::size_t>(c)];
            for (std::size_t i = 0; i < db.size(); ++i)
                db[i] = 0.0f;
            tankLp_[static_cast<std::size_t>(c)] = 0.0;
            tankDcX_[static_cast<std::size_t>(c)] = 0.0;
            tankDcY_[static_cast<std::size_t>(c)] = 0.0;
            tankWrite_[static_cast<std::size_t>(c)] = 0;
            diffWrite_[static_cast<std::size_t>(c)] = 0;
        }
        for (std::size_t i = 0; i < shiftBufL_.size(); ++i) {
            shiftBufL_[i] = 0.0f;
            shiftBufR_[i] = 0.0f;
        }
        roomWrite_ = 0;
        shiftWrite_ = 0;
        shiftPhase_ = 0.0;
        spinPhase_ = 0.0;
        roomLpL_ = 0.0;
        roomLpR_ = 0.0;
        smoothRoomMix_ = 0.0;
        smoothTankMix_ = 0.0;
        smoothSize_ = 0.5;
        scrubIdx_ = 0;
        smoothInit_ = false;
    }

    void process(double& ioL, double& ioR, double roomMix, double tankMix, double size01, double decay01,
                 double glideSt, double damp01, double spin01) noexcept HBA_NONBLOCKING {
        if (roomSize_ <= 0 || tankSize_ <= 0)
            return;

        const auto& pace = pace_(
            [](double sr) noexcept HBA_NONBLOCKING {
                return Pace{1.0 - std::exp(-1.0 / (0.008 * sr)), 1.0 - std::exp(-1.0 / (0.025 * sr)),
                            std::clamp(std::exp(-kTwoPi * 12.0 / sr), 0.99, 0.9999)};
            },
            sr_);
        const double alphaMix = pace.mix;
        const double alphaSize = pace.size;
        const double clampedSize = std::clamp(size01, 0.0, 1.0);
        if (!smoothInit_) {
            smoothRoomMix_ = roomMix;
            smoothTankMix_ = tankMix;
            smoothSize_ = clampedSize;
            smoothInit_ = true;
        } else {
            smoothRoomMix_ += (roomMix - smoothRoomMix_) * alphaMix;
            smoothTankMix_ += (tankMix - smoothTankMix_) * alphaMix;
            smoothSize_ += (clampedSize - smoothSize_) * alphaSize;
        }

        const double dryL = ioL;
        const double dryR = ioR;

        // 1. Stereo Early-Reflection Micro-Room (6 prime-spaced stereo reflection taps with fractional read).
        double roomOutL = 0.0;
        double roomOutR = 0.0;
        if (smoothRoomMix_ > 1.0e-5 || roomMix > 1.0e-5) {
            const double dampA = roomDamp_(
                [](double damp, double sr) noexcept HBA_NONBLOCKING {
                    return std::exp(-kTwoPi * (2200.0 + 9800.0 * (1.0 - damp)) / sr);
                },
                damp01, sr_);
            roomLpL_ = (1.0 - dampA) * dryL + dampA * roomLpL_;
            roomLpR_ = (1.0 - dampA) * dryR + dampA * roomLpR_;

            roomL_[static_cast<std::size_t>(roomWrite_)] = static_cast<float>(roomLpL_);
            roomR_[static_cast<std::size_t>(roomWrite_)] = static_cast<float>(roomLpR_);

            const double sizeScale = 0.55 + 0.85 * smoothSize_;
            constexpr std::array<double, 6> kTapMsL{4.3, 9.7, 15.1, 21.8, 28.4, 35.9};
            constexpr std::array<double, 6> kTapMsR{5.1, 11.3, 17.6, 23.9, 31.2, 38.7};
            constexpr std::array<double, 6> kTapGain{0.34, -0.28, 0.24, -0.20, 0.16, -0.13};

            for (int t = 0; t < 6; ++t) {
                const auto tu = static_cast<std::size_t>(t);
                const double dLf =
                    std::clamp(kTapMsL[tu] * 0.001 * sizeScale * sr_, 1.0, static_cast<double>(roomMask_ - 2));
                const double dRf =
                    std::clamp(kTapMsR[tu] * 0.001 * sizeScale * sr_, 1.0, static_cast<double>(roomMask_ - 2));
                const int dL0 = static_cast<int>(dLf);
                const int dR0 = static_cast<int>(dRf);
                const double fL = dLf - static_cast<double>(dL0);
                const double fR = dRf - static_cast<double>(dR0);
                const double sL0 =
                    static_cast<double>(roomL_[static_cast<std::size_t>((roomWrite_ - dL0) & roomMask_)]);
                const double sL1 =
                    static_cast<double>(roomL_[static_cast<std::size_t>((roomWrite_ - dL0 - 1) & roomMask_)]);
                const double sR0 =
                    static_cast<double>(roomR_[static_cast<std::size_t>((roomWrite_ - dR0) & roomMask_)]);
                const double sR1 =
                    static_cast<double>(roomR_[static_cast<std::size_t>((roomWrite_ - dR0 - 1) & roomMask_)]);
                const double sL = sL0 + (sL1 - sL0) * fL;
                const double sR = sR0 + (sR1 - sR0) * fR;
                // Cross-reflections create tangible physical stereo chamber geometry.
                roomOutL += kTapGain[tu] * (0.78 * sL + 0.22 * sR);
                roomOutR += kTapGain[tu] * (0.78 * sR + 0.22 * sL);
            }
            roomWrite_ = (roomWrite_ + 1) & roomMask_;
        } else {
            // O(1) silent scrub of early-reflection ring so re-enabling is burst-free.
            for (int k = 0; k < 4; ++k) {
                const std::size_t idx = static_cast<std::size_t>((roomWrite_ + k) & roomMask_);
                roomL_[idx] = 0.0f;
                roomR_[idx] = 0.0f;
            }
            roomWrite_ = (roomWrite_ + 4) & roomMask_;
            roomLpL_ = 0.0;
            roomLpR_ = 0.0;
        }

        // 2. 4-Line Hadamard Glide/Pitch-Shifted Feedback Diffusion Tank.
        double tankOutL = 0.0;
        double tankOutR = 0.0;
        if (smoothTankMix_ > 1.0e-5 || tankMix > 1.0e-5) {
            const double size = smoothSize_;
            const double fb = feedback(decay01);
            const double dampPole = tankDamp_(
                [](double damp, double sr) noexcept HBA_NONBLOCKING {
                    const double dampHz = 18000.0 * std::pow(900.0 / 18000.0, std::clamp(damp, 0.0, 1.0));
                    return std::clamp(std::exp(-kTwoPi * std::min(dampHz, 0.44 * sr) / sr), 0.0, 0.999);
                },
                damp01, sr_);
            const double dcPole = pace.dc;

            const double spinHz = 0.12 + 2.4 * std::clamp(spin01, 0.0, 1.0);
            spinPhase_ += spinHz / sr_;
            if (spinPhase_ >= 1.0)
                spinPhase_ -= 1.0;

            const double sizeMult = sizeScale(size);

            std::array<double, 4> tapped{};
            for (int c = 0; c < 4; ++c) {
                const auto cu = static_cast<std::size_t>(c);
                const double modDepthMs = (0.25 + 1.10 * spin01) * std::sin(kTwoPi * (spinPhase_ + 0.25 * c));
                const double dSamples = std::clamp((kTankMs[cu] * sizeMult + modDepthMs) * 0.001 * sr_, 4.0,
                                                   static_cast<double>(tankMask_ - 2));
                const int d0 = static_cast<int>(dSamples);
                const double frac = dSamples - static_cast<double>(d0);
                const auto& buf = tankBuf_[cu];
                const int w = tankWrite_[cu];
                const double s0 = static_cast<double>(buf[static_cast<std::size_t>((w - d0) & tankMask_)]);
                const double s1 = static_cast<double>(buf[static_cast<std::size_t>((w - d0 - 1) & tankMask_)]);
                double v = s0 + (s1 - s0) * frac;

                // Allpass diffuser in each tank leg.
                const int dd = std::clamp(static_cast<int>(kDiffMs[cu] * 0.001 * sr_), 2, diffMask_ - 2);
                auto& db = diffBuf_[cu];
                const int dw = diffWrite_[cu];
                const double dTap = static_cast<double>(db[static_cast<std::size_t>((dw - dd) & diffMask_)]);
                const double dIn = v + kDiffGain * dTap;
                db[static_cast<std::size_t>(dw)] = static_cast<float>(std::clamp(dIn, -4.0, 4.0));
                diffWrite_[cu] = (dw + 1) & diffMask_;
                v = dTap - kDiffGain * dIn;

                // HF damping + DC blocker inside feedback loop.
                tankLp_[cu] = (1.0 - dampPole) * v + dampPole * tankLp_[cu];
                const double dc = tankLp_[cu] - tankDcX_[cu] + dcPole * tankDcY_[cu];
                tankDcX_[cu] = tankLp_[cu];
                tankDcY_[cu] = dc;
                tapped[cu] = dc;
            }

            // Orthonormal 4x4 Hadamard matrix H4 / 2 (strictly energy-conserving!).
            const double h0 = 0.5 * (tapped[0] + tapped[1] + tapped[2] + tapped[3]);
            const double h1 = 0.5 * (tapped[0] - tapped[1] + tapped[2] - tapped[3]);
            const double h2 = 0.5 * (tapped[0] + tapped[1] - tapped[2] - tapped[3]);
            const double h3 = 0.5 * (tapped[0] - tapped[1] - tapped[2] + tapped[3]);

            // Optional Glide Pitch-Shifter in the feedback loop (bypassed cleanly when |glideSt| < 0.05 st!).
            double fb0 = h0;
            double fb1 = h1;
            double fb2 = h2;
            double fb3 = h3;
            const double absGlide = std::abs(glideSt);
            if (absGlide >= 0.05) {
                const double ratio = glideRatio_(std::clamp(glideSt, -12.0, 12.0) / 12.0);
                const double winSamples = std::clamp(0.042 * sr_, 64.0, static_cast<double>(shiftMask_ - 8));
                shiftPhase_ += (1.0 - ratio) / winSamples;
                shiftPhase_ -= std::floor(shiftPhase_);

                const double pA = shiftPhase_;
                const double pB = pA + 0.5 - std::floor(pA + 0.5);
                const double wA = 0.5 - 0.5 * std::cos(kTwoPi * pA);
                const double wB = 0.5 - 0.5 * std::cos(kTwoPi * pB);

                const double inShL = 0.5 * (h0 + h2);
                const double inShR = 0.5 * (h1 + h3);
                shiftBufL_[static_cast<std::size_t>(shiftWrite_)] = static_cast<float>(std::clamp(inShL, -4.0, 4.0));
                shiftBufR_[static_cast<std::size_t>(shiftWrite_)] = static_cast<float>(std::clamp(inShR, -4.0, 4.0));

                auto readFrac = [&](const std::vector<float>& b, double d) noexcept HBA_NONBLOCKING {
                    const double dc = std::clamp(d, 1.0, static_cast<double>(shiftMask_ - 2));
                    const int i0 = static_cast<int>(dc);
                    const double fr = dc - static_cast<double>(i0);
                    const double a = static_cast<double>(b[static_cast<std::size_t>((shiftWrite_ - i0) & shiftMask_)]);
                    const double c =
                        static_cast<double>(b[static_cast<std::size_t>((shiftWrite_ - i0 - 1) & shiftMask_)]);
                    return a + (c - a) * fr;
                };

                const double dA = 2.0 + pA * winSamples;
                const double dB = 2.0 + pB * winSamples;
                const double shL = wA * readFrac(shiftBufL_, dA) + wB * readFrac(shiftBufL_, dB);
                const double shR = wA * readFrac(shiftBufR_, dA) + wB * readFrac(shiftBufR_, dB);
                shiftWrite_ = (shiftWrite_ + 1) & shiftMask_;

                // Blend shifted shimmer smoothly with unshifted Hadamard core so it stays warm, lush, and musical.
                const double glideAmt = std::min(1.0, absGlide / 1.5) * 0.42;
                fb0 = h0 * (1.0 - glideAmt) + shL * glideAmt;
                fb1 = h1 * (1.0 - glideAmt) + shR * glideAmt;
                fb2 = h2 * (1.0 - glideAmt) + shR * glideAmt;
                fb3 = h3 * (1.0 - glideAmt) - shL * glideAmt;
            } else {
                // Incrementally scrub pitch-shifter ring while Glide is idle so turning Glide up never bursts stale
                // audio!
                for (int k = 0; k < 4; ++k) {
                    const std::size_t si = static_cast<std::size_t>((shiftWrite_ + k) & shiftMask_);
                    shiftBufL_[si] = 0.0f;
                    shiftBufR_[si] = 0.0f;
                }
                shiftWrite_ = (shiftWrite_ + 4) & shiftMask_;
            }

            const std::array<double, 4> inLegs{
                dryL * 0.5 + fb * fb0,
                dryR * 0.5 + fb * fb1,
                (dryL - dryR) * 0.35 + fb * fb2,
                (dryL + dryR) * 0.35 + fb * fb3,
            };
            for (int c = 0; c < 4; ++c) {
                const auto cu = static_cast<std::size_t>(c);
                double wv = inLegs[cu];
                if (!std::isfinite(wv))
                    wv = 0.0;
                // Gentle passive headroom ceiling inside feedback loop
                wv = std::tanh(wv * 0.65) / 0.65;
                tankBuf_[cu][static_cast<std::size_t>(tankWrite_[cu])] = static_cast<float>(wv);
                tankWrite_[cu] = (tankWrite_[cu] + 1) & tankMask_;
            }

            tankOutL = 0.55 * (tapped[0] + tapped[2] + 0.35 * tapped[1]);
            tankOutR = 0.55 * (tapped[1] + tapped[3] - 0.35 * tapped[0]);
        } else {
            // O(1) incremental ring scrub across all tank/diff/shift buffers when muted (prevents stale burst on
            // unmute!).
            for (int step = 0; step < 16; ++step) {
                const int ti = (scrubIdx_ + step) & tankMask_;
                const int di = (scrubIdx_ + step) & diffMask_;
                const int si = (scrubIdx_ + step) & shiftMask_;
                for (int c = 0; c < 4; ++c) {
                    tankBuf_[static_cast<std::size_t>(c)][static_cast<std::size_t>(ti)] = 0.0f;
                    diffBuf_[static_cast<std::size_t>(c)][static_cast<std::size_t>(di)] = 0.0f;
                }
                shiftBufL_[static_cast<std::size_t>(si)] = 0.0f;
                shiftBufR_[static_cast<std::size_t>(si)] = 0.0f;
            }
            scrubIdx_ = (scrubIdx_ + 16) & tankMask_;
            for (int c = 0; c < 4; ++c) {
                tankLp_[static_cast<std::size_t>(c)] = 0.0;
                tankDcX_[static_cast<std::size_t>(c)] = 0.0;
                tankDcY_[static_cast<std::size_t>(c)] = 0.0;
            }
        }

        const double dryKeep = 1.0 - 0.35 * smoothTankMix_ - 0.18 * smoothRoomMix_;
        ioL = dryL * dryKeep + roomOutL * smoothRoomMix_ * 0.95 + tankOutL * smoothTankMix_ * 0.90;
        ioR = dryR * dryKeep + roomOutR * smoothRoomMix_ * 0.95 + tankOutR * smoothTankMix_ * 0.90;
    }

  private:
    struct Pace {
        double mix = 0.0, size = 0.0, dc = 0.0;
    };
    hba::dsp::LastValue<1, Pace> pace_{};
    hba::dsp::LastValue<2> roomDamp_{}, tankDamp_{};
    hba::dsp::LastExp2 glideRatio_{};

    // Mutually prime line times and the allpass diffuser in each line.
    static constexpr std::array<double, 4> kTankMs{29.3, 37.9, 49.1, 61.7};
    static constexpr std::array<double, 4> kDiffMs{5.3, 8.9, 13.1, 17.7};
    static constexpr double kDiffGain = 0.56;

    static double sizeScale(double size) noexcept HBA_NONBLOCKING { return 0.50 + 1.35 * size; }
    static double feedback(double decay01) noexcept HBA_NONBLOCKING {
        return 0.16 + 0.78 * std::clamp(decay01, 0.0, 0.96);
    }

    static int nextPow2(int n) noexcept {
        int p = 64;
        while (p < n)
            p <<= 1;
        return p;
    }

    double sr_ = 48000.0;

    int roomSize_ = 0;
    int roomMask_ = 0;
    int roomWrite_ = 0;
    std::vector<float> roomL_;
    std::vector<float> roomR_;
    double roomLpL_ = 0.0;
    double roomLpR_ = 0.0;

    int tankSize_ = 0;
    int tankMask_ = 0;
    std::array<std::vector<float>, 4> tankBuf_{};
    std::array<int, 4> tankWrite_{};
    std::array<double, 4> tankLp_{};
    std::array<double, 4> tankDcX_{};
    std::array<double, 4> tankDcY_{};

    int diffSize_ = 0;
    int diffMask_ = 0;
    std::array<std::vector<float>, 4> diffBuf_{};
    std::array<int, 4> diffWrite_{};

    int shiftSize_ = 0;
    int shiftMask_ = 0;
    int shiftWrite_ = 0;
    double shiftPhase_ = 0.0;
    std::vector<float> shiftBufL_;
    std::vector<float> shiftBufR_;

    double spinPhase_ = 0.0;
    double smoothRoomMix_ = 0.0;
    double smoothTankMix_ = 0.0;
    double smoothSize_ = 0.5;
    int scrubIdx_ = 0;
    bool smoothInit_ = false;
};

} // namespace vt
