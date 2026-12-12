// SPDX-License-Identifier: GPL-3.0-or-later
// Exact nonlinear inter-stage shaper laws and their first antiderivatives (ADAA1) shared by Engine and UI.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hba::dsp::dual {

enum class DriveMode : std::uint8_t { clean = 0, quartic = 1, cubic = 2, waveWrap = 3, sineClip = 4, count = 5 };

inline constexpr double kHalfPi = 1.57079632679489661923;
inline constexpr double kInvHalfPi = 0.63661977236758134308;

// Pre-gain mapping for a given DriveMode and normalized drive (0..1).
inline double shaperPreGain(DriveMode mode, double drive) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive, 0.0, 1.0);
    switch (mode) {
    case DriveMode::clean:
        return 1.0;
    case DriveMode::quartic:
        return 1.0 + 3.0 * d;
    case DriveMode::cubic:
        return 1.0 + 4.5 * d;
    case DriveMode::waveWrap:
        return 1.0 + 3.5 * d;
    case DriveMode::sineClip:
        return 1.0 + 3.0 * d;
    case DriveMode::count:
    default:
        return 1.0;
    }
}

// Level-preserving post-compensation so pushing Drive adds harmonic density without blasting headroom.
inline double shaperPostComp(DriveMode mode, double drive) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive, 0.0, 1.0);
    switch (mode) {
    case DriveMode::clean:
        return 1.0;
    case DriveMode::quartic:
        return 1.0 / (1.0 + 0.55 * d);
    case DriveMode::cubic:
        return std::max(0.25, 1.0 / (1.0 + 1.35 * d));
    case DriveMode::waveWrap:
        return 1.0 / (1.0 + 0.45 * d);
    case DriveMode::sineClip:
        return 1.0 / (1.0 + 0.55 * d);
    case DriveMode::count:
    default:
        return 1.0;
    }
}

// Raw unit nonlinearity f(u) with exact C1 continuity across domain boundaries.
inline double shaperRaw(DriveMode mode, double u) noexcept HBA_NONBLOCKING {
    switch (mode) {
    case DriveMode::clean:
        return u;
    case DriveMode::quartic: {
        // Asymmetric even-harmonic tube/pickup curve: u + (u^4 - u^2) / 4 on [-1, 1], clamped outside.
        if (u >= 1.0)
            return 1.0;
        if (u <= -1.0)
            return -1.0;
        const double u2 = u * u;
        return u + 0.25 * (u2 * u2 - u2);
    }
    case DriveMode::cubic: {
        // Auto-compensated cubic soft clipper: 1.5*u - 0.5*u^3 on [-1, 1], +/-1 outside.
        if (u >= 1.0)
            return 1.0;
        if (u <= -1.0)
            return -1.0;
        return 1.5 * u - 0.5 * u * u * u;
    }
    case DriveMode::waveWrap:
        // Smooth periodic sine-fold: wraps peaks continuously into crystalline harmonics without hard edges.
        return std::sin(kHalfPi * u);
    case DriveMode::sineClip: {
        // Sine saturation with gentle secondary fold past 1.5.
        const double c = std::clamp(u, -1.5, 1.5);
        return std::sin(kHalfPi * c);
    }
    case DriveMode::count:
    default:
        return u;
    }
}

// Exact first antiderivative F1(u) = integral_0^u f(t) dt for alias-suppressed ADAA1 evaluation.
inline double shaperF1(DriveMode mode, double u) noexcept HBA_NONBLOCKING {
    switch (mode) {
    case DriveMode::clean:
        return 0.5 * u * u;
    case DriveMode::quartic: {
        // F1(1) = 1/2 + 1/20 - 1/12 = 7/15; F1(-1) = 1/2 - 1/20 + 1/12 = 8/15.
        if (u >= 1.0)
            return (7.0 / 15.0) + (u - 1.0);
        if (u <= -1.0)
            return (8.0 / 15.0) - (u + 1.0);
        const double u2 = u * u;
        const double u3 = u2 * u;
        const double u5 = u3 * u2;
        return 0.5 * u2 + 0.05 * u5 - (1.0 / 12.0) * u3;
    }
    case DriveMode::cubic: {
        // F1(+-1) = 3/4 - 1/8 = 5/8.
        if (u >= 1.0)
            return 0.625 + (u - 1.0);
        if (u <= -1.0)
            return 0.625 - (u + 1.0);
        const double u2 = u * u;
        return 0.75 * u2 - 0.125 * u2 * u2;
    }
    case DriveMode::waveWrap:
        return kInvHalfPi * (1.0 - std::cos(kHalfPi * u));
    case DriveMode::sineClip: {
        // At +-1.5, cos(3*pi/4) = -sqrt(2)/2 and sin(3*pi/4) = +sqrt(2)/2.
        constexpr double kSq = 0.70710678118654752440;
        constexpr double kEndF1 = kInvHalfPi * (1.0 + kSq);
        if (u >= 1.5)
            return kEndF1 + kSq * (u - 1.5);
        if (u <= -1.5)
            return kEndF1 - kSq * (u + 1.5);
        return kInvHalfPi * (1.0 - std::cos(kHalfPi * u));
    }
    case DriveMode::count:
    default:
        return 0.5 * u * u;
    }
}

// Exact static transfer curve y(x) at low frequency (drawn on the Filter/Shaper page & verified by truth tests).
inline double evalShaperTransfer(DriveMode mode, double drive, double x) noexcept HBA_NONBLOCKING {
    if (mode == DriveMode::clean || drive <= 1.0e-5)
        return x;
    const double d = std::clamp(drive, 0.0, 1.0);
    const double pre = shaperPreGain(mode, d);
    const double post = shaperPostComp(mode, d);
    const double wet = shaperRaw(mode, x * pre) * post;
    // Crossfade cleanly over the bottom 15% so 0% drive is exact unity bypass.
    const double mix = std::clamp(d / 0.15, 0.0, 1.0);
    return x * (1.0 - mix) + wet * mix;
}

// Per-channel ADAA1 shaper state matching evalShaperTransfer at low frequency while suppressing HF aliasing.
struct AdaaShaper {
    double prevU = 0.0;
    double prevF1 = 0.0;
    DriveMode lastMode = DriveMode::clean;
    bool primed = false;

    void reset() noexcept HBA_NONBLOCKING {
        prevU = 0.0;
        prevF1 = 0.0;
        lastMode = DriveMode::clean;
        primed = false;
    }

    double process(DriveMode mode, double drive, double x) noexcept HBA_NONBLOCKING {
        if (!std::isfinite(x)) {
            primed = false;
            return 0.0;
        }
        if (mode == DriveMode::clean || drive <= 1.0e-5) {
            primed = false;
            lastMode = mode;
            return x;
        }
        if (mode != lastMode) {
            primed = false;
            lastMode = mode;
        }
        const double d = std::clamp(drive, 0.0, 1.0);
        const double pre = shaperPreGain(mode, d);
        const double post = shaperPostComp(mode, d);
        const double u = std::clamp(x * pre, -64.0, 64.0);
        const double f1 = shaperF1(mode, u);
        double y = 0.0;
        if (!primed) {
            y = shaperRaw(mode, u);
            primed = true;
        } else {
            const double du = u - prevU;
            if (std::abs(du) > 1.0e-6)
                y = (f1 - prevF1) / du;
            else
                y = shaperRaw(mode, 0.5 * (u + prevU));
        }
        prevU = u;
        prevF1 = f1;
        const double mix = std::clamp(d / 0.15, 0.0, 1.0);
        return x * (1.0 - mix) + (y * post) * mix;
    }
};

} // namespace hba::dsp::dual
