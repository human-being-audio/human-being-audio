// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// 8x8 Kronecker Unitary Diffusion Halo with 2-stage allpass input diffusion, Catmull-Rom delay &
// octave-up shimmer interpolation, pre-shimmer low-cut / air smoothing, and port-Hamiltonian
// PassiveEnergyTank regulation (hba/dsp/scattering.h).
// Zero-allocation and [[clang::nonblocking]] clean.
#pragma once

#include "ts/halo_law.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/scattering.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ts::detail {

inline double readCircularCatmullRom(const float* buf, std::size_t mask, double pos) noexcept HBA_NONBLOCKING {
    const double base = std::floor(pos);
    const double t = pos - base;
    const auto i1 = static_cast<std::size_t>(static_cast<std::int64_t>(base)) & mask;
    const auto i0 = (i1 - 1u) & mask;
    const auto i2 = (i1 + 1u) & mask;
    const auto i3 = (i1 + 2u) & mask;

    const double y0 = static_cast<double>(buf[i0]);
    const double y1 = static_cast<double>(buf[i1]);
    const double y2 = static_cast<double>(buf[i2]);
    const double y3 = static_cast<double>(buf[i3]);

    const double a0 = -0.5 * y0 + 1.5 * y1 - 1.5 * y2 + 0.5 * y3;
    const double a1 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double a2 = -0.5 * y0 + 0.5 * y2;
    return ((a0 * t + a1) * t + a2) * t + y1;
}

// Unity-magnitude Schroeder allpass input diffuser so sharp plucks bloom into smooth cloud immediately.
struct HaloAllpass {
    static constexpr std::size_t kCap = 2048u;
    static constexpr std::size_t kMask = kCap - 1u;

    std::array<float, kCap> buf{};
    std::size_t writePos = 0u;
    std::size_t delaySamples = 240u;

    void prepare(double delayMs, double sr) noexcept HBA_NONBLOCKING {
        delaySamples = static_cast<std::size_t>(
            std::clamp(std::llround(delayMs * 0.001 * sr), 16ll, static_cast<long long>(kCap - 8u)));
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : buf)
            x = 0.0f;
        writePos = 0u;
    }

    double process(double x, double g = 0.52) noexcept HBA_NONBLOCKING {
        const std::size_t rPos = (writePos - delaySamples) & kMask;
        const double d = static_cast<double>(buf[rPos]);
        const double v = x + g * d;
        buf[writePos] = static_cast<float>(std::clamp(v, -4.0, 4.0));
        writePos = (writePos + 1u) & kMask;
        return d - g * v;
    }
};

class KroneckerHalo {
  public:
    static constexpr std::size_t kLines = 8u;
    // Max line length handles up to 192 kHz (72 ms * 192000 = 13824 -> 16384 power-of-two mask).
    static constexpr std::size_t kLineCap = 16384u;
    static constexpr std::size_t kLineMask = kLineCap - 1u;
    // The shimmer's window at 192 kHz is 8192 samples, and a read reaches a little past it.
    static constexpr std::size_t kShimCap = 16384u;
    static constexpr std::size_t kShimMask = kShimCap - 1u;

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sr_ = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, 8000.0, 192000.0);
        for (std::size_t i = 0u; i < kLines; ++i)
            baseDelay_[i] = std::clamp(kHaloLineMs[i] * 0.001 * sr_, 64.0, static_cast<double>(kLineCap - 64u));
        diffL_[0].prepare(4.73, sr_);
        diffL_[1].prepare(7.91, sr_);
        diffR_[0].prepare(5.31, sr_);
        diffR_[1].prepare(8.87, sr_);
        shimHpCoef_ = 1.0 - std::exp(-hba::dsp::kTwoPi * 260.0 / sr_);
        shimLpCoef_ = 1.0 - std::exp(-hba::dsp::kTwoPi * std::min(10500.0, 0.42 * sr_) / sr_);
        dcPole_ = std::exp(-hba::dsp::kTwoPi * 10.0 / sr_);
        modDepth_ = 0.00055 * sr_; // ±0.55 ms subtle liquid motion
        const double lfoStep = hba::dsp::kTwoPi * 0.28 / sr_;
        lfoStepCos_ = std::cos(lfoStep);
        lfoStepSin_ = std::sin(lfoStep);
        for (std::size_t i = 0u; i < kLines; ++i) {
            const double off = static_cast<double>(i) * (hba::dsp::kTwoPi / static_cast<double>(kLines));
            phaseOffCos_[i] = std::cos(off);
            phaseOffSin_[i] = std::sin(off);
        }
        // The window's length sets how far from the octave the shifter lands, so past 48 kHz it stays as long in time.
        winSamples_ = std::clamp(0.055 * sr_, 512.0, 2048.0 * std::max(1.0, sr_ / 48000.0));
        shimStep_ = 1.0 / winSamples_;
        shimStepCos_ = std::cos(hba::dsp::kTwoPi * shimStep_);
        shimStepSin_ = std::sin(hba::dsp::kTwoPi * shimStep_);
        scattering_ = hba::dsp::KroneckerScattering8::make(0.92);
        tank_.prepare(sr_);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& buf : lines_)
            for (auto& x : buf)
                x = 0.0f;
        for (auto& ap : diffL_)
            ap.reset();
        for (auto& ap : diffR_)
            ap.reset();
        for (auto& x : writePos_)
            x = 0u;
        for (auto& x : dampState_)
            x = 0.0;
        for (auto& x : dcX_)
            x = 0.0;
        for (auto& x : dcY_)
            x = 0.0;
        for (auto& x : shimBufL_)
            x = 0.0f;
        for (auto& x : shimBufR_)
            x = 0.0f;
        shimHpL_ = 0.0;
        shimHpR_ = 0.0;
        shimLpL_ = 0.0;
        shimLpR_ = 0.0;
        shimWrite_ = 0u;
        shimPhase_ = 0.0;
        shimCos_ = 1.0;
        shimSin_ = 0.0;
        lfoCos_ = 1.0;
        lfoSin_ = 0.0;
        lfoRenorm_ = 0;
        lastDecayMs_ = -1.0;
        lastDampHz_ = -1.0;
        energy_ = 0.0;
        tank_.reset();
    }

    void updateBlock(double decayMs, double dampHz) noexcept HBA_NONBLOCKING {
        const double clampedDecay = std::clamp(decayMs, 100.0, 10000.0);
        if (clampedDecay != lastDecayMs_) {
            lastDecayMs_ = clampedDecay;
            const double decaySec = clampedDecay * 0.001;
            for (std::size_t i = 0u; i < kLines; ++i) {
                const double lineSec = baseDelay_[i] / sr_;
                fb_[i] = haloFall(lineSec, decaySec);
            }
        }
        const double clampedDamp = std::clamp(dampHz, 500.0, 0.44 * sr_);
        if (clampedDamp != lastDampHz_) {
            lastDampHz_ = clampedDamp;
            dampCoef_ = haloDampCoef(clampedDamp, sr_);
        }
    }

    bool isQuiet() const noexcept HBA_NONBLOCKING { return energy_ < 1.0e-12; }

    void process(double inL, double inR, double shimmerAmt, double& wetL, double& wetR) noexcept HBA_NONBLOCKING {
        const double shim = std::clamp(shimmerAmt, 0.0, 1.0);

        // 2-stage unity-magnitude stereo allpass input pre-diffusion removes early-echo slap on plucks.
        const double difInL = diffL_[1].process(diffL_[0].process(inL, 0.54), 0.48);
        const double difInR = diffR_[1].process(diffR_[0].process(inR, 0.54), 0.48);

        // Gentle chorus LFO (0.28 Hz) via incremental phasor (zero sin() per sample).
        const double nextCos = lfoCos_ * lfoStepCos_ - lfoSin_ * lfoStepSin_;
        const double nextSin = lfoSin_ * lfoStepCos_ + lfoCos_ * lfoStepSin_;
        lfoCos_ = nextCos;
        lfoSin_ = nextSin;
        if ((++lfoRenorm_ & 255) == 0) {
            const double inv = 1.0 / std::hypot(lfoCos_, lfoSin_);
            lfoCos_ *= inv;
            lfoSin_ *= inv;
        }

        std::array<double, kLines> tap{};
        double tapEnergy = 0.0;
        for (std::size_t i = 0u; i < kLines; ++i) {
            const double sinAng = lfoSin_ * phaseOffCos_[i] + lfoCos_ * phaseOffSin_[i];
            const double delay =
                std::clamp(baseDelay_[i] + modDepth_ * sinAng, 32.0, static_cast<double>(kLineCap - 16u));
            const double readIdx = static_cast<double>(writePos_[i]) - delay + static_cast<double>(kLineCap);
            // 4-point Catmull-Rom delay read keeps high-frequency shimmer crisp at every LFO phase.
            const double raw = readCircularCatmullRom(lines_[i].data(), kLineMask, readIdx);

            // High-frequency air damping + sample-rate-invariant DC blocker inside each tank line.
            dampState_[i] += dampCoef_ * (raw - dampState_[i]);
            const double dcOut = dampState_[i] - dcX_[i] + dcPole_ * dcY_[i];
            dcX_[i] = dampState_[i];
            dcY_[i] = dcOut;

            tap[i] = dcOut * fb_[i];
            tapEnergy += tap[i] * tap[i];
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

        // Smooth dual-window Hann octave-up shimmer shifter with Catmull-Rom interpolation + band conditioning.
        double shimL = 0.0;
        double shimR = 0.0;
        if (shim > 1.0e-4) {
            // 260 Hz HPF before octave shift keeps shimmer airy and prevents low-mid mud buildup.
            shimHpL_ += shimHpCoef_ * (outL - shimHpL_);
            shimHpR_ += shimHpCoef_ * (outR - shimHpR_);
            shimBufL_[shimWrite_] = static_cast<float>(outL - shimHpL_);
            shimBufR_[shimWrite_] = static_cast<float>(outR - shimHpR_);

            shimPhase_ += shimStep_;
            if (shimPhase_ >= 1.0) {
                shimPhase_ -= 1.0;
                shimCos_ = std::cos(hba::dsp::kTwoPi * shimPhase_);
                shimSin_ = std::sin(hba::dsp::kTwoPi * shimPhase_);
            } else {
                const double nc = shimCos_ * shimStepCos_ - shimSin_ * shimStepSin_;
                const double ns = shimSin_ * shimStepCos_ + shimCos_ * shimStepSin_;
                shimCos_ = nc;
                shimSin_ = ns;
            }
            // Opposite-phase Hann windows: wA = 0.5 * (1 - cos(2*pi*ph)), wB = 0.5 * (1 + cos(2*pi*ph)).
            const double wA = 0.5 * (1.0 - shimCos_);
            const double wB = 0.5 * (1.0 + shimCos_);
            const double phB = shimPhase_ + 0.5 >= 1.0 ? shimPhase_ - 0.5 : shimPhase_ + 0.5;
            const double rPosA =
                static_cast<double>(shimWrite_) - (1.0 - shimPhase_) * winSamples_ + static_cast<double>(kShimCap);
            const double rPosB =
                static_cast<double>(shimWrite_) - (1.0 - phB) * winSamples_ + static_cast<double>(kShimCap);

            const double rawShimL = readCircularCatmullRom(shimBufL_.data(), kShimMask, rPosA) * wA +
                                    readCircularCatmullRom(shimBufL_.data(), kShimMask, rPosB) * wB;
            const double rawShimR = readCircularCatmullRom(shimBufR_.data(), kShimMask, rPosA) * wA +
                                    readCircularCatmullRom(shimBufR_.data(), kShimMask, rPosB) * wB;
            // Gentle 10.5 kHz crystalline smoothing keeps repeated octave feedback silky.
            shimLpL_ += shimLpCoef_ * (rawShimL - shimLpL_);
            shimLpR_ += shimLpCoef_ * (rawShimR - shimLpR_);
            shimL = shimLpL_;
            shimR = shimLpR_;
            shimWrite_ = (shimWrite_ + 1u) & kShimMask;
        }

        // Inject diffused stereo input + subtle shimmer feedback symmetrically across the 8 unitary lines.
        const double injScale = 0.50;
        const double fbShim = kHaloShimmerFeed * shim;
        const double feedL = difInL * injScale + shimR * fbShim;
        const double feedR = difInR * injScale + shimL * fbShim;
        constexpr std::array<double, kLines> kSignL{1.0, 0.0, -1.0, 0.0, 1.0, 0.0, -1.0, 0.0};
        constexpr std::array<double, kLines> kSignR{0.0, 1.0, 0.0, -1.0, 0.0, 1.0, 0.0, -1.0};

        for (std::size_t i = 0u; i < kLines; ++i) {
            const double v = tap[i] + kSignL[i] * feedL + kSignR[i] * feedR;
            lines_[i][writePos_[i]] = static_cast<float>(std::clamp(v, -4.0, 4.0));
            writePos_[i] = (writePos_[i] + 1u) & kLineMask;
        }

        const double inEnergy = inL * inL + inR * inR;
        energy_ = energy_ * 0.999 + 0.001 * (tapEnergy + inEnergy);
        if (inEnergy > energy_)
            energy_ = inEnergy;

        wetL = outL + kHaloShimmerReturn * shim * shimL;
        wetR = outR + kHaloShimmerReturn * shim * shimR;
    }

  private:
    double sr_ = 48000.0;
    std::array<double, kLines> baseDelay_{};
    std::array<double, kLines> fb_{};
    std::array<double, kLines> phaseOffCos_{};
    std::array<double, kLines> phaseOffSin_{};
    std::array<std::array<float, kLineCap>, kLines> lines_{};
    std::array<HaloAllpass, 2> diffL_{};
    std::array<HaloAllpass, 2> diffR_{};
    std::array<std::size_t, kLines> writePos_{};
    std::array<double, kLines> dampState_{};
    std::array<double, kLines> dcX_{};
    std::array<double, kLines> dcY_{};

    std::array<float, kShimCap> shimBufL_{};
    std::array<float, kShimCap> shimBufR_{};
    double shimHpCoef_ = 0.03;
    double shimLpCoef_ = 0.75;
    double dcPole_ = 0.9987;
    double dampCoef_ = 0.5;
    double lastDecayMs_ = -1.0;
    double lastDampHz_ = -1.0;
    double modDepth_ = 26.4;
    double lfoStepCos_ = 1.0;
    double lfoStepSin_ = 0.0;
    double lfoCos_ = 1.0;
    double lfoSin_ = 0.0;
    int lfoRenorm_ = 0;
    double winSamples_ = 2048.0;
    double shimStep_ = 1.0 / 2048.0;
    double shimStepCos_ = 1.0;
    double shimStepSin_ = 0.0;
    double shimCos_ = 1.0;
    double shimSin_ = 0.0;
    double shimHpL_ = 0.0;
    double shimHpR_ = 0.0;
    double shimLpL_ = 0.0;
    double shimLpR_ = 0.0;
    std::size_t shimWrite_ = 0u;
    double shimPhase_ = 0.0;
    double energy_ = 0.0;

    hba::dsp::KroneckerScattering8 scattering_{};
    hba::dsp::PassiveEnergyTank tank_{};
};

} // namespace ts::detail
