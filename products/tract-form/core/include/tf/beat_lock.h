// SPDX-License-Identifier: AGPL-3.0-or-later
// Beat lock: the reese voices sit a constant offset in Hz from f0 x their ratios, so they beat once per
// division. The engine plays it and the Voices page prints it, so both read one definition.
#pragma once

#include "tf/feel.h"
#include "tf/params.h"

#include <cmath>
#include <cstddef>

namespace tf {

// Each voice's share of the Beat lock offset: voice A runs at f0 ratioA + d sA,
// voice B at f0 ratioB + d sB, with sA - sB = +-1 so the fundamentals beat
// exactly once per division. The magnitudes are in proportion to |aDetune| and
// |bDetune|. The direction follows the larger detune: A moves with the sign of
// (aDetune - bDetune) and B the other way, so opposite detunes (the usual
// reese) keep their own signs. Both zero (or equal) split +0.5 / -0.5.
struct BeatLockShares {
    double a = 0.5, b = -0.5;
};

inline BeatLockShares beatLockShares(double aDetune, double bDetune) noexcept {
    const double magA = std::abs(aDetune), magB = std::abs(bDetune);
    const double total = magA + magB;
    if (total <= 1e-9)
        return {};
    const double direction = aDetune - bDetune >= 0.0 ? 1.0 : -1.0;
    return {direction * magA / total, -direction * magB / total};
}

// Which division Beat (0..1) selects while Beat lock is on, and its beat frequency in Hz at `bpm`.
inline int beatLockDivision(double beat) noexcept {
    return feel::beatLockIndex(static_cast<float>(beat), static_cast<int>(kBeatLockQuarters.size()));
}
inline double beatLockHz(double bpm, double beat) noexcept {
    return bpm / 60.0 / kBeatLockQuarters[static_cast<std::size_t>(beatLockDivision(beat))];
}

} // namespace tf
