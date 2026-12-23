// SPDX-License-Identifier: GPL-3.0-or-later
// Unison stacks: detune offsets, the detune response and an equal-power gain.
// The oscillator itself stays with the product; this is the bookkeeping every
// stacked voice shares.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp {

inline constexpr int kMaxUnison = 7;

// Detune offsets in units of the stack's spread, centre first, then outwards.
// A stack of n voices plays the first n entries.
using UnisonOffsets = std::array<double, kMaxUnison>;

// Symmetric golden-ratio spacing.
inline constexpr UnisonOffsets kSymmetricOffsets{0.0, 0.275, -0.275, 0.618, -0.618, 1.0, -1.0};

// Piecewise linear (0..25% -> 0..0.03162) to exponential 10^(2*(x-1)) (25..100%)
// unison detune response: fine micro-chorusing at low settings, wide swarm at high.
inline double hyperDetuneCurve(double x01) noexcept HBA_NONBLOCKING {
    const double x = std::isfinite(x01) ? std::clamp(x01, 0.0, 1.0) : 0.0;
    constexpr double kKnee = 0.03162277660168379; // 10^(-1.5)
    if (x <= 0.25)
        return x * (kKnee / 0.25);
    return std::pow(10.0, 2.0 * (x - 1.0));
}

// Expanding total detune span as voice density increases from 1..9:
// grows linearly as 0.375 + 0.125 * (density - 1) so adding voices widens the swarm.
inline double hyperSpreadSpan(double density) noexcept HBA_NONBLOCKING {
    const double d = std::isfinite(density) ? std::clamp(density, 1.0, 9.0) : 1.0;
    return 0.375 + 0.125 * (d - 1.0);
}

// Constant-power 1/sqrt(density) RMS gain for uncorrelated unison stacks.
inline double hyperRmsGain(double density) noexcept HBA_NONBLOCKING {
    const double d = std::isfinite(density) ? std::clamp(density, 1.0, 9.0) : 1.0;
    return 1.0 / std::sqrt(d);
}

} // namespace hba::dsp
