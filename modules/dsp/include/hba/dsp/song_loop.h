// SPDX-License-Identifier: GPL-3.0-or-later
// The loop a host says its song is going round, and which pass of it a position belongs to.
//
// A block starts where the host says it is and is counted on from there past the loop's end: that is pass 0, the
// music past the end is the start of pass 1, and so on.
#pragma once

#include "nonblocking.h"

#include <algorithm>
#include <cmath>

namespace hba::dsp {

struct SongLoop {
    double start = 0.0; // quarters
    double end = 0.0;   // at or before `start`: the host said nothing, or isn't looping

    bool operator==(const SongLoop&) const = default;

    // A loop shorter than this has no room for a note, and could hold a block in thousands of passes.
    static constexpr double kShortest = 1.0 / 64.0;
    static constexpr double kRounding = 1.0e-9; // under a thousandth of a sample

    // This loop, for a block that starts at `ppq`: a song past the end plays on without going round.
    constexpr SongLoop from(double ppq) const noexcept HBA_NONBLOCKING {
        return end - start >= kShortest && ppq < end - kRounding ? *this : SongLoop{};
    }

    constexpr bool on() const noexcept HBA_NONBLOCKING { return start < end; }
    constexpr double length() const noexcept HBA_NONBLOCKING { return end - start; }

    // The pass counted-on position `ppq` is in: 0 before the end, wherever the song came from.
    int pass(double ppq) const noexcept HBA_NONBLOCKING {
        return on() && ppq >= end - kRounding ? static_cast<int>(std::floor((ppq - start + kRounding) / length())) : 0;
    }

    // Counted-on position `ppq`, as the song has it. Rounding never leaves it before the start, on the step before.
    double place(double ppq) const noexcept HBA_NONBLOCKING {
        const int passed = pass(ppq);
        return passed > 0 ? std::max(start, ppq - passed * length()) : ppq;
    }

    // How often the host went back round this loop, the last block's, to be at `ppq` where `predicted` was counted on
    // to. A tempo that moved inside that block can turn it a little before or after the prediction has it.
    int turns(double ppq, double predicted) const noexcept HBA_NONBLOCKING {
        constexpr double kEarly = 0.125; // beats, as a jump ahead is allowed in transport_run.h
        if (!on() || predicted < end - kEarly)
            return 0;
        return std::max(0, static_cast<int>(std::lround(std::min((predicted - ppq) / length(), 1.0e6))));
    }

    // Whether a host that let its block run on past the end went back to the start itself, not to as far beyond it.
    bool restarted(double ppq, double predicted) const noexcept HBA_NONBLOCKING {
        return turns(ppq, predicted) > 0 && predicted > end && std::abs(ppq - start) < kShortest;
    }
};

} // namespace hba::dsp
