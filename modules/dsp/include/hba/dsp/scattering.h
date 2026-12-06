// SPDX-License-Identifier: GPL-3.0-or-later
// Shared real-time scattering and sparse-reflection primitives for feedback delay networks,
// nonlinear shimmer spaces, and playable feedback instruments:
//   - KroneckerScattering8: exact 8x8 orthogonal matrix built as R(a) (x) R(b) (x) R(c)
//     from three 2x2 Givens rotations. Preserves Euclidean norm ||Mx||_2 == ||x||_2 for every
//     diffusion angle in [0, pi/4], from uncoupled identity (0) to Hadamard diffusion (pi/4).
//   - PassiveEnergyTank: port-Hamiltonian power regulator that bounds loop energy smoothly
//     when nonlinear saturation or pitch-shifting sits inside a feedback network.
//   - DarkVelvetSequence: deterministic sparse ternary pulse sequence with variable boxcar
//     pulse width (Fagerstrom et al., DAFx-22) and arbitrary non-exponential temporal contour.
//
// Zero-allocation on all audio-path methods and [[clang::nonblocking]] clean.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hba::dsp {

// Fast, exact 4x4 orthogonal scattering transform via 2 Kronecker Givens butterfly stages
// (4 rotations total, 16 multiplies, zero matrix memory, exact det = +1, ||Mx||_2 = ||x||_2).
// `diffusion` in [0, 1] maps smoothly from Identity (0) to Hadamard-equivalent dense mixing (1).
struct KroneckerScattering4 {
    double c0 = 1.0, s0 = 0.0;
    double c1 = 1.0, s1 = 0.0;

    static KroneckerScattering4 make(double diffusion) noexcept HBA_NONBLOCKING {
        const double d = std::isfinite(diffusion) ? std::clamp(diffusion, 0.0, 1.0) : 0.0;
        const double a0 = 0.25 * kPi * d;
        const double a1 = 0.25 * kPi * std::min(1.0, d * (1.10 - 0.10 * d));
        return {std::cos(a0), std::sin(a0), std::cos(a1), std::sin(a1)};
    }

    void apply(std::array<double, 4>& v) const noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < 4; i += 2) {
            const double x = v[i];
            const double y = v[i + 1];
            v[i] = c0 * x + s0 * y;
            v[i + 1] = -s0 * x + c0 * y;
        }
        for (std::size_t k = 0; k < 2; ++k) {
            const double x = v[k];
            const double y = v[k + 2];
            v[k] = c1 * x + s1 * y;
            v[k + 2] = -s1 * x + c1 * y;
        }
    }
};

// Fast, exact 8x8 orthogonal scattering transform via 3 Kronecker Givens butterfly stages
// (12 rotations total, 48 multiplies, zero matrix memory, exact det = +1, ||Mx||_2 = ||x||_2).
// `diffusion` in [0, 1] maps smoothly from Identity (0) to Hadamard-equivalent dense mixing (1).
struct KroneckerScattering8 {
    double c0 = 1.0, s0 = 0.0;
    double c1 = 1.0, s1 = 0.0;
    double c2 = 1.0, s2 = 0.0;

    static KroneckerScattering8 make(double diffusion) noexcept HBA_NONBLOCKING {
        const double d = std::isfinite(diffusion) ? std::clamp(diffusion, 0.0, 1.0) : 0.0;
        // Slightly staggered angles at mid-diffusion keep modal coupling rich while converging
        // to exact pi/4 (1/sqrt(2)) on all three stages at d = 1.0.
        const double a0 = 0.25 * kPi * d;
        const double a1 = 0.25 * kPi * std::min(1.0, d * (1.12 - 0.12 * d));
        const double a2 = 0.25 * kPi * d * (0.85 + 0.15 * d);
        return {std::cos(a0), std::sin(a0), std::cos(a1), std::sin(a1), std::cos(a2), std::sin(a2)};
    }

    static KroneckerScattering8 fromAngles(double a0, double a1, double a2) noexcept HBA_NONBLOCKING {
        return {std::cos(a0), std::sin(a0), std::cos(a1), std::sin(a1), std::cos(a2), std::sin(a2)};
    }

    void apply(std::array<double, 8>& v) const noexcept HBA_NONBLOCKING {
        // Stage 0: stride 1 (pairs 0-1, 2-3, 4-5, 6-7)
        for (std::size_t i = 0; i < 8; i += 2) {
            const double x = v[i];
            const double y = v[i + 1];
            v[i] = c0 * x + s0 * y;
            v[i + 1] = -s0 * x + c0 * y;
        }
        // Stage 1: stride 2 (pairs 0-2, 1-3, 4-6, 5-7)
        for (std::size_t base = 0; base < 8; base += 4) {
            for (std::size_t k = 0; k < 2; ++k) {
                const double x = v[base + k];
                const double y = v[base + k + 2];
                v[base + k] = c1 * x + s1 * y;
                v[base + k + 2] = -s1 * x + c1 * y;
            }
        }
        // Stage 2: stride 4 (pairs 0-4, 1-5, 2-6, 3-7)
        for (std::size_t k = 0; k < 4; ++k) {
            const double x = v[k];
            const double y = v[k + 4];
            v[k] = c2 * x + s2 * y;
            v[k + 4] = -s2 * x + c2 * y;
        }
    }
};

// Passive energy-tank regulator for nonlinear feedback networks: measures instantaneous
// multi-channel state energy and softly compresses loop gain whenever energy rises toward
// `ceilingEnergy`, preventing runaway oscillation under supercritical drive or in-loop pitch shift
// while staying unity (1.0) on normal linear tails.
class PassiveEnergyTank {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        const double dt = 1.0 / sr;
        attackCoef_ = onePoleCoef(0.0025, dt);
        releaseCoef_ = onePoleCoef(0.060, dt);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        energy_ = 0.0;
        gain_ = 1.0;
    }

    // Returns a strictly bounded multiplier in (0, 1] for an N-channel feedback vector.
    template <std::size_t N>
    double regulate(const std::array<double, N>& state, double ceilingEnergy = 1.0) noexcept HBA_NONBLOCKING {
        double sumSq = 0.0;
        for (std::size_t i = 0; i < N; ++i) {
            const double s = std::isfinite(state[i]) ? state[i] : 0.0;
            sumSq += s * s;
        }
        const double meanEnergy = sumSq / static_cast<double>(N);
        const double coef = meanEnergy > energy_ ? attackCoef_ : releaseCoef_;
        energy_ += coef * (meanEnergy - energy_);

        const double ceilE = std::max(ceilingEnergy, 1.0e-6);
        const double ratio = energy_ / ceilE;
        // Exact unity below 0.5 * ceiling; smooth inverse-square-root asymptote above.
        if (ratio <= 0.5) {
            gain_ = 1.0;
        } else {
            const double excess = ratio - 0.5;
            gain_ = 1.0 / std::sqrt(1.0 + 2.0 * excess + excess * excess);
        }
        return gain_;
    }

    double energy() const noexcept HBA_NONBLOCKING { return energy_; }
    double gain() const noexcept HBA_NONBLOCKING { return gain_; }

  private:
    double attackCoef_ = 0.01;
    double releaseCoef_ = 0.0005;
    double energy_ = 0.0;
    double gain_ = 1.0;
};

// Analytical non-exponential temporal envelope used by Dark Velvet Noise reflections and its UI
// display: `u` in [0, 1] is normalized time across the DVN window; `shape` in [-1, 1] morphs
// smoothly from tight exponential room decay (-1) through balanced architectural decay (0) to
// upward reverse-suction swell (+1), with a raised-cosine edge window at both boundaries.
inline double nonExponentialContour(double u, double shape) noexcept HBA_NONBLOCKING {
    const double t = std::clamp(u, 0.0, 1.0);
    const double s = std::isfinite(shape) ? std::clamp(shape, -1.0, 1.0) : 0.0;
    double env = 1.0;
    if (s <= 0.0) {
        // Steepness grows smoothly from -18 dB across the window (s=0) to -44 dB (s=-1).
        const double rate = 2.1 - 3.0 * s;
        env = std::exp(-rate * t);
    } else {
        // Crossfade from mild exponential decay (s=0) through flat plateau to reverse suction swell (s=+1).
        const double expPart = std::exp(-2.1 * (1.0 - 0.65 * s) * t);
        const double swellPower = 1.35 + 1.45 * s;
        const double swellPart = std::pow(t, swellPower);
        env = (1.0 - s) * expPart + s * swellPart;
    }
    // Gentle 2.5% fade-in and 3.5% raised-cosine shut at the tail edge prevent hard truncation clicks.
    if (t < 0.025 && s > 0.0) {
        const double w = 0.5 - 0.5 * std::cos(kPi * (t / 0.025));
        env *= (1.0 - s) + s * w;
    }
    if (t > 0.965) {
        const double rem = (1.0 - t) / 0.035;
        env *= 0.5 - 0.5 * std::cos(kPi * std::clamp(rem, 0.0, 1.0));
    }
    return std::clamp(env, 0.0, 1.0);
}

// Analytical magnitude response (linear gain, 0..1) of a Dark Velvet Noise boxcar pulse of width W
// samples at `hz` and `sampleRate`. Matches the boxcar running-sum filter |sin(pi*W*f/fs)/(W*sin(pi*f/fs))|.
inline double dvnPulseMagnitude(double hz, double pulseWidthSamples, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::max(sampleRate, 8000.0);
    const double w = std::max(1.0, pulseWidthSamples);
    const double f = std::clamp(hz, 0.0, 0.499999 * sr);
    const double theta = kPi * f / sr;
    if (theta < 1.0e-9)
        return 1.0;
    const double den = w * std::sin(theta);
    if (std::abs(den) < 1.0e-12)
        return 1.0;
    return std::abs(std::sin(w * theta) / den);
}

// Deterministic sparse Dark Velvet Noise pulse descriptor (stereo decorrelated).
struct DvnPulse {
    double normTime = 0.0;   // stratified position in [0, 1)
    float sign = 1.0f;       // +1 or -1
    float widthScale = 1.0f; // per-pulse randomized width multiplier [0.65..1.45]
    float pan = 0.0f;        // -1..1 stereo placement
};

// Generates a fixed-size deterministic golden-ratio stratified Dark Velvet Noise pulse table.
// Guarantees zero metallic comb periodicity and balanced left/right stereo energy.
template <std::size_t N> constexpr std::array<DvnPulse, N> makeDvnTable(std::uint32_t seed = 0x517cc1b7u) noexcept {
    std::array<DvnPulse, N> out{};
    std::uint32_t state = seed;
    const auto nextU32 = [&state]() constexpr noexcept -> std::uint32_t {
        state ^= state << 13u;
        state ^= state >> 17u;
        state ^= state << 5u;
        return state;
    };
    const auto nextUnit = [&nextU32]() constexpr noexcept -> double {
        return static_cast<double>(nextU32() & 0x00ffffffu) / static_cast<double>(0x01000000u);
    };
    // Golden-ratio coprime stride orders the N strata so every prefix 0..M (for Density sweeps)
    // spans [0, 1) uniformly without truncating late reflections or suction swells.
    std::size_t stride = N > 1u ? static_cast<std::size_t>(static_cast<double>(N) * 0.6180339887498949) : 1u;
    if (stride < 1u)
        stride = 1u;
    const auto gcd = [](std::size_t a, std::size_t b) constexpr noexcept {
        while (b != 0u) {
            const std::size_t r = a % b;
            a = b;
            b = r;
        }
        return a;
    };
    while (N > 1u && gcd(stride, N) != 1u)
        stride = (stride + 1u) % N;
    if (stride == 0u)
        stride = 1u;

    for (std::size_t i = 0; i < N; ++i) {
        const double cell = 1.0 / static_cast<double>(N);
        const std::size_t stratum = (i * stride) % N;
        // Stratified placement inside each grid cell avoids clustering while breaking periodicity.
        const double jitter = 0.12 + 0.76 * nextUnit();
        out[i].normTime = (static_cast<double>(stratum) + jitter) * cell;
        out[i].sign = (i & 1u) == 0u ? (nextUnit() < 0.7 ? 1.0f : -1.0f) : (nextUnit() < 0.7 ? -1.0f : 1.0f);
        out[i].widthScale = static_cast<float>(0.65 + 0.80 * nextUnit());
        // Alternating stereo bias with subtle jitter keeps early reflections wide and balanced.
        const double basePan = ((i & 1u) == 0u ? -1.0 : 1.0) * (0.35 + 0.65 * nextUnit());
        out[i].pan = static_cast<float>(std::clamp(basePan, -1.0, 1.0));
    }
    return out;
}

} // namespace hba::dsp
