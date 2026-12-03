// SPDX-License-Identifier: AGPL-3.0-or-later
// Gain staging, shared by the engine and the interface (the Sub page's SPLIT, the Output page's LEVEL).
//
// Everything before the output works under an internal full scale of 1, and Ceiling is a gain after
// it: moving Ceiling changes the level and nothing else. The growl's clipper and limiter work at a
// fixed ceiling of their own, so Sub, Ceiling and Limit never change how hard the growl is driven;
// Sub is the sub's level. With Limit on, the growl's limiter (not its clipper) makes room for a hot
// sub, and the gain it takes is what the meter's gain reduction shows.
#pragma once

#include <algorithm>

namespace tf::staging {

// The peaks are kept this far under full scale, for inter-sample peaks (-0.3 dB).
inline constexpr double kMargin = 0.96605;
// The growl's own ceiling: where the default patch's growl has always sat (what a sub at 50 % and the
// default split, 0.4914 at its peak, leaves under the margin at the default Ceiling of -0.3 dB, in
// units of that Ceiling), so the default patch's clipper works exactly as it did when it was tuned.
inline constexpr double kGrowlCeiling = 0.4574;
// The growl clipper's two passes clip at these fractions of it (the second trims what the first's
// high-pass lifts, so the limiter after them only catches overshoot).
inline constexpr double kClipCeiling0 = 0.85 * kGrowlCeiling;
inline constexpr double kClipCeiling1 = 0.73 * kGrowlCeiling;
// A sub at or above the margin leaves the growl this much (-60 dB).
inline constexpr double kGrowlFloor = 1e-3;

// Limit on: the growl limiter's threshold (before Growl level) that keeps growl x growlLevel plus a sub
// peaking at `subPeak` under the margin. kGrowlCeiling while the sub leaves the growl room.
inline double growlThreshold(double subPeak, double growlLevel) noexcept {
    const double room = std::max(kMargin - subPeak, kGrowlFloor);
    return growlLevel * kGrowlCeiling > room ? std::max(room / growlLevel, kGrowlFloor) : kGrowlCeiling;
}

// The gain Limit takes off the growl in steady state to make that room (1 while there is room).
inline double growlRoomGain(double subPeak, double growlLevel) noexcept {
    return growlThreshold(subPeak, growlLevel) / kGrowlCeiling;
}

} // namespace tf::staging
