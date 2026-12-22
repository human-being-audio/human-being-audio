// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The oscillator mix, read by the engine and drawn by the editor: Balance (-1..1) is Osc 2's share of an
// equal-power crossfade, so at the centre each oscillator plays at cos(pi/4) = 71 % of its full level
// (and the two together at the level either has alone).
#pragma once

#include <algorithm>
#include <cmath>

namespace vl {

// Both oscillators play at this gain times their share's (an equal-power pair sums to 1 in power).
inline constexpr double kOscMixLevel = 1.15;

struct OscMixGains {
    double osc1 = 1.0, osc2 = 0.0; // 0..1 of each oscillator's full level
};

inline OscMixGains oscMixGains(double balance) noexcept {
    const double share = std::clamp((balance + 1.0) * 0.5, 0.0, 1.0);
    constexpr double kQuarter = 1.5707963267948966;
    return {std::cos(share * kQuarter), std::sin(share * kQuarter)};
}

} // namespace vl
