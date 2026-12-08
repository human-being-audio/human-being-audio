// SPDX-License-Identifier: AGPL-3.0-or-later
// 8x8 Kronecker Unitary Diffusion Halo with smooth dual-window octave shimmer and
// port-Hamiltonian PassiveEnergyTank regulation (hba/dsp/scattering.h).
// Zero-allocation and [[clang::nonblocking]] clean.
#pragma once

#include "ts/nonblocking.h"

#include <hba/dsp/control.h>
#include <hba/dsp/scattering.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace ts::detail {

class KroneckerHalo {
  public:
    static constexpr std::size_t kLines = 8u;
    // Max line length handles up to 192 kHz (72 ms * 192000 = 13824 -> 16384 power-of-two mask).
    static constexpr std::size_t kLineCap = 16384u;
    static constexpr std::size_t kLineMask = kLineCap - 1u;
    static constexpr std::size_t kShimCap = 4096u;
    static constexpr std::size_t kShimMask = kShimCap - 1u;

    void prepare(double sampleRate) noexcept TS_NONBLOCKING {
        sr_ = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, 8000.0, 192000.0);
        // Mutually prime architectural reflection times (23.7 .. 67.3 ms) for zero metallic periodicity.
        constexpr std::array<double, kLines> kBaseMs{23.71, 29.17, 34.93, 41.29, 47.83, 53.47, 60.11, 67.33};
        for (std::size_t i = 0u; i < kLines; ++i)
            baseDelay_[i] = std::clamp(kBaseMs[i] * 0.001 * sr_, 64.0, static_cast<double>(kLineCap - 64u));
        scattering_ = hba::dsp::KroneckerScattering8::make(0.92);
        tank_.prepare(sr_);
        reset();
    }

    void reset() noexcept TS_NONBLOCKING {
        for (auto& buf : lines_)
            buf.fill(0.0f);
        writePos_.fill(0u);
        dampState_.fill(0.0);
        dcX_.fill(0.0);
        dcY_.fill(0.0);
        shimBufL_.fill(0.0f);
        shimBufR_.fill(0.0f);
        shimWrite_ = 0u;
        shimPhase_ = 0.0;
        lfoPhase_ = 0.0;
        tank_.reset();
    }

    void process(double inL, double inR, double decayMs, double dampHz, double shimmerAmt, double& wetL,
                 double& wetR) noexcept TS_NONBLOCKING {
        const double decaySec = std::clamp(decayMs * 0.001, 0.10, 10.0);
        const double dampCoef = 1.0 - std::exp(-hba::dsp::kTwoPi * std::clamp(dampHz, 500.0, 0.44 * sr_) / sr_);
        const double shim = std::clamp(shimmerAmt, 0.0, 1.0);

        // Gentle chorus LFO (0.28 Hz) prevents static comb ringing without audible pitch wobble.
        lfoPhase_ += hba::dsp::kTwoPi * 0.28 / sr_;
        if (lfoPhase_ >= hba::dsp::kTwoPi)
            lfoPhase_ -= hba::dsp::kTwoPi;
        const double modDepth = 0.00055 * sr_; // ±0.55 ms subtle liquid motion

        std::array<double, kLines> tap{};
        for (std::size_t i = 0u; i < kLines; ++i) {
            const double ang = lfoPhase_ + static_cast<double>(i) * (hba::dsp::kTwoPi / static_cast<double>(kLines));
            const double delay =
                std::clamp(baseDelay_[i] + modDepth * std::sin(ang), 32.0, static_cast<double>(kLineCap - 16u));
            const double readIdx = static_cast<double>(writePos_[i]) - delay + static_cast<double>(kLineCap);
            const std::size_t i0 = static_cast<std::size_t>(readIdx) & kLineMask;
            const std::size_t i1 = (i0 + 1u) & kLineMask;
            const double frac = readIdx - std::floor(readIdx);
            const double raw =
                static_cast<double>(lines_[i][i0]) * (1.0 - frac) + static_cast<double>(lines_[i][i1]) * frac;

            // High-frequency air damping + gentle DC blocker inside each tank line.
            dampState_[i] += dampCoef * (raw - dampState_[i]);
            const double dcOut = dampState_[i] - dcX_[i] + 0.9992 * dcY_[i];
            dcX_[i] = dampState_[i];
            dcY_[i] = dcOut;

            // Exact RT60 feedback per line length: g_i = 10^(-3 * delaySec / rt60).
            const double lineSec = baseDelay_[i] / sr_;
            const double fb = std::pow(10.0, -3.0 * lineSec / decaySec);
            tap[i] = dcOut * fb;
        }

        // Exact 8x8 orthogonal Kronecker scattering (||Mx||_2 == ||x||_2).
        scattering_.apply(tap);

        // Port-Hamiltonian PassiveEnergyTank caps runaway shimmer energy smoothly.
        const double tankGain = tank_.regulate(tap, 0.85);
        for (std::size_t i = 0u; i < kLines; ++i)
            tap[i] *= tankGain;

        // Stereo decorrelated readout sum across alternating lines (energy-normalized).
        constexpr double kOutScale = 0.3535533905932738; // 1 / sqrt(8)
        const double outL = (tap[0] + tap[2] - tap[4] + tap[6]) * kOutScale;
        const double outR = (tap[1] - tap[3] + tap[5] + tap[7]) * kOutScale;

        // Smooth dual-window Hann octave-up shimmer shifter (read at 2x speed, zero clicks!).
        double shimL = 0.0;
        double shimR = 0.0;
        if (shim > 1.0e-4) {
            shimBufL_[shimWrite_] = static_cast<float>(outL);
            shimBufR_[shimWrite_] = static_cast<float>(outR);
            const double winSamples = std::clamp(0.055 * sr_, 512.0, 2048.0);
            shimPhase_ += 1.0 / winSamples;
            if (shimPhase_ >= 1.0)
                shimPhase_ -= 1.0;

            const auto readShim = [&](double ph, const std::array<float, kShimCap>& buf) noexcept TS_NONBLOCKING {
                const double delay = (1.0 - ph) * winSamples;
                const double rPos = static_cast<double>(shimWrite_) - delay + static_cast<double>(kShimCap);
                const std::size_t idx0 = static_cast<std::size_t>(rPos) & kShimMask;
                const std::size_t idx1 = (idx0 + 1u) & kShimMask;
                const double fr = rPos - std::floor(rPos);
                const double w = 0.5 * (1.0 - std::cos(hba::dsp::kTwoPi * ph));
                return (static_cast<double>(buf[idx0]) * (1.0 - fr) + static_cast<double>(buf[idx1]) * fr) * w;
            };
            const double phB = shimPhase_ + 0.5 >= 1.0 ? shimPhase_ - 0.5 : shimPhase_ + 0.5;
            shimL = readShim(shimPhase_, shimBufL_) + readShim(phB, shimBufL_);
            shimR = readShim(shimPhase_, shimBufR_) + readShim(phB, shimBufR_);
            shimWrite_ = (shimWrite_ + 1u) & kShimMask;
        }

        // Inject stereo input + subtle shimmer feedback symmetrically across the 8 unitary lines.
        const double injScale = 0.50;
        const double fbShim = 0.32 * shim;
        const double feedL = inL * injScale + shimR * fbShim;
        const double feedR = inR * injScale + shimL * fbShim;
        constexpr std::array<double, kLines> kSignL{1.0, 0.0, -1.0, 0.0, 1.0, 0.0, -1.0, 0.0};
        constexpr std::array<double, kLines> kSignR{0.0, 1.0, 0.0, -1.0, 0.0, 1.0, 0.0, -1.0};

        for (std::size_t i = 0u; i < kLines; ++i) {
            const double v = tap[i] + kSignL[i] * feedL + kSignR[i] * feedR;
            lines_[i][writePos_[i]] = static_cast<float>(std::clamp(v, -4.0, 4.0));
            writePos_[i] = (writePos_[i] + 1u) & kLineMask;
        }

        wetL = outL + 0.45 * shim * shimL;
        wetR = outR + 0.45 * shim * shimR;
    }

  private:
    double sr_ = 48000.0;
    std::array<double, kLines> baseDelay_{};
    std::array<std::array<float, kLineCap>, kLines> lines_{};
    std::array<std::size_t, kLines> writePos_{};
    std::array<double, kLines> dampState_{};
    std::array<double, kLines> dcX_{};
    std::array<double, kLines> dcY_{};

    std::array<float, kShimCap> shimBufL_{};
    std::array<float, kShimCap> shimBufR_{};
    std::size_t shimWrite_ = 0u;
    double shimPhase_ = 0.0;
    double lfoPhase_ = 0.0;

    hba::dsp::KroneckerScattering8 scattering_{};
    hba::dsp::PassiveEnergyTank tank_{};
};

} // namespace ts::detail
