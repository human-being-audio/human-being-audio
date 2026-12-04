// SPDX-License-Identifier: GPL-3.0-or-later
// Nonlinear zero-delay-feedback synth filters built from TPT one-poles
// (V. Zavalishin, "The Art of VA Filter Design", rev. 2.1, chs. 3-5).
//
// Each filter solves its feedback loop linearly for the current sample, then
// saturates the loop input and runs the stages with it. Saturating inside the
// loop keeps self-oscillation bounded at any resonance, and the one linear
// solve per sample keeps the cost fixed, which [[clang::nonblocking]] needs.
//
// `g` is the pre-warped cutoff, tan(pi fc / fs) (SvfCoefs::prewarp).
#pragma once

#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hba::dsp {

// Soft saturation with unit slope at zero that levels off at +-limit: limit * tanh(x / limit),
// i.e. softClip (limiter.h) with no linear knee. Non-finite input or limit returns 0.
inline double softSaturate(double x, double limit) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(limit) || !(limit > 0.0))
        return 0.0;
    return softClip(x, 0.0, limit);
}

// Four TPT one-poles under global negative feedback (the Moog ladder's
// topology). `k` is the feedback, 0..4; the linear loop self-oscillates at the
// cutoff from k = 4. `drive` scales the input into the saturated loop.
class TptLadder {
  public:
    static constexpr double kSelfOscillation = 4.0;

    void reset() noexcept HBA_NONBLOCKING { s_.fill(0.0); }

    double process(double x, double g, double k, double drive) noexcept HBA_NONBLOCKING {
        const double G = g / (1.0 + g);
        const double a = 1.0 - G;
        // Each stage is y = G in + a s; the cascade's output is G^4 u + sigma.
        const double G2 = G * G;
        const double G4 = G2 * G2;
        const double sigma = a * (G2 * G * s_[0] + G2 * s_[1] + G * s_[2] + s_[3]);
        const double in = drive * x;
        const double estimate = (G4 * in + sigma) / (1.0 + k * G4);
        double y = softSaturate(in - k * estimate, kLimit);
        for (double& s : s_) {
            const double v = (y - s) * G;
            y = v + s;
            s = y + v;
        }
        return y;
    }

  private:
    static constexpr double kLimit = 1.5;
    std::array<double, 4> s_{};
};

// The Korg 35 low-pass of the MS-20: two TPT one-poles with the output fed
// back, through a one-pole high-pass, positively. `k` is the feedback, 0..2;
// the linear loop self-oscillates at the cutoff from k = 2. Unity gain at DC.
class TptKorg35 {
  public:
    static constexpr double kSelfOscillation = 2.0;

    void reset() noexcept HBA_NONBLOCKING { s1_ = s2_ = sh_ = 0.0; }

    double process(double x, double g, double k, double drive) noexcept HBA_NONBLOCKING {
        const double G = g / (1.0 + g);
        const double a = 1.0 - G;
        const double in = drive * x;
        // First low-pass.
        const double v1 = (in - s1_) * G;
        const double y1 = v1 + s1_;
        s1_ = y1 + v1;
        // y = G u + a s2 with u = y1 + k hp(y), hp(y) = a (y - sh): solve for y.
        const double denom = 1.0 - G * k * a;
        const double safeDenom = std::abs(denom) > 1.0e-6 ? denom : (denom < 0.0 ? -1.0e-6 : 1.0e-6);
        const double estimate = (G * y1 - G * k * a * sh_ + a * s2_) / safeDenom;
        const double u = softSaturate(y1 + k * a * (estimate - sh_), kLimit);
        const double v2 = (u - s2_) * G;
        const double y = v2 + s2_;
        s2_ = y + v2;
        // The feedback high-pass's own low-pass state.
        const double vh = (y - sh_) * G;
        sh_ = vh + sh_ + vh;
        return y;
    }

  private:
    static constexpr double kLimit = 1.5;
    double s1_ = 0.0, s2_ = 0.0, sh_ = 0.0;
};

// Four-pole ZDF/TPT analog ladder with selectable 1..4 pole tap (6/12/18/24 dB/oct),
// optional post-Pole-1 saturation (Pole 1 pre-filters HF harmonics linearly before
// saturation; Poles 2-4 smooth generated distortion harmonics), passband bass
// compensation, and a -84 dBFS thermal noise seeder so self-oscillation blooms
// organically even from zero input.
class TptPostPole1Ladder {
  public:
    // The loop's feedback for a resonance: silky up to about 0.88, self-oscillating from 0.896 (k = 4).
    static double feedbackFor(double res01) noexcept HBA_NONBLOCKING { return 4.65 * res01 * (0.62 + 0.38 * res01); }
    // The passband compensation: what the feedback takes from the bass, given back at the input.
    static double inputGainFor(double res01) noexcept HBA_NONBLOCKING { return 1.0 + 0.32 * res01; }
    // The cutoff's travel the loop is solved over.
    static double safeG(double g) noexcept HBA_NONBLOCKING {
        return std::isfinite(g) ? std::clamp(g, 1.0e-5, 20.0) : 0.1;
    }

    void reset(std::uint32_t seed = 0x23456789u) noexcept HBA_NONBLOCKING {
        s_.fill(0.0);
        rng_.seed(seed);
    }

    double process(double x, double g, double res01, int poles = 4, bool postPole1Sat = true,
                   double drive = 1.0) noexcept HBA_NONBLOCKING {
        if (!std::isfinite(x))
            x = 0.0;
        const double gSafe = safeG(g);
        const double G = gSafe / (1.0 + gSafe);
        const double a = 1.0 - G;
        const double G2 = G * G;
        const double G4 = G2 * G2;

        const double r = std::isfinite(res01) ? std::clamp(res01, 0.0, 1.0) : 0.0;
        // Silky musical resonance up to ~0.88, crisp organic self-oscillation above 0.90 (k > 4.0)
        const double k = feedbackFor(r);

        // -84 dBFS thermal noise seeder guarantees organic self-oscillation from silence
        const double thermalNoise = 6.3e-5 * rng_.nextBipolar();
        const double in = x * drive * inputGainFor(r) + thermalNoise;

        const double sigma = a * (G2 * G * s_[0] + G2 * s_[1] + G * s_[2] + s_[3]);
        const double y4Est = (G4 * in + sigma) / (1.0 + k * G4);

        const auto onePole = [G](double u, double& state) noexcept HBA_NONBLOCKING {
            const double v = (u - state) * G;
            const double y = v + state;
            state = y + v;
            return y;
        };

        double y1 = 0.0;
        double y2 = 0.0;
        double y3 = 0.0;
        double y4 = 0.0;

        if (postPole1Sat) {
            const double u0 = softSaturate(in - k * y4Est, 2.8);
            y1 = onePole(u0, s_[0]);
            const double y1Sat = softSaturate(y1, 1.35);
            y2 = onePole(y1Sat, s_[1]);
            y3 = onePole(y2, s_[2]);
            y4 = onePole(y3, s_[3]);
        } else {
            const double u0 = softSaturate(in - k * y4Est, 1.45);
            y1 = onePole(u0, s_[0]);
            y2 = onePole(y1, s_[1]);
            y3 = onePole(y2, s_[2]);
            y4 = onePole(y3, s_[3]);
        }

        switch (poles) {
        case 1:
            return y1;
        case 2:
            return y2;
        case 3:
            return y3;
        default:
            return y4;
        }
    }

  private:
    std::array<double, 4> s_{};
    XorShift32 rng_{0x23456789u};
};

} // namespace hba::dsp
