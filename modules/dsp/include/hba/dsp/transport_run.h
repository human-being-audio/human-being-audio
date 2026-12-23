// SPDX-License-Identifier: GPL-3.0-or-later
// Whether the host plays on from the last block, or was moved: a loop, a locate, anything its tempo does not explain.
#pragma once

#include "nonblocking.h"

#include <algorithm>

namespace hba::dsp {

class TransportRun {
  public:
    // Behind the last block's prediction by more than this many beats is a loop or a jump back; ahead by more, a jump.
    static constexpr double kBackBeats = 1.0 / 64.0;
    static constexpr double kAheadBeats = 0.125;
    // 8192 samples at 44.1 kHz, rounded up.
    static constexpr double kLongestBlockSeconds = 0.2;

    // `ahead` is how many beats past the last block's prediction the host now is. Once a block, with its tempo.
    bool moved(double ahead, double bpm) noexcept HBA_NONBLOCKING {
        // The prediction holds the tempo a block starts at, and a host adds up one that moves inside it: the block
        // ends somewhere between where the two tempos lead.
        const double drift = bpm_ > 0.0 ? (bpm - bpm_) / 60.0 * kLongestBlockSeconds : 0.0;
        bpm_ = bpm;
        return ahead < std::min(drift, 0.0) - kBackBeats || ahead > std::max(drift, 0.0) + kAheadBeats;
    }

  private:
    double bpm_ = 0.0;
};

} // namespace hba::dsp
