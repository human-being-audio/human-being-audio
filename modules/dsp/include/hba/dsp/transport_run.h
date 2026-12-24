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
    // 8192 samples at 44.1 kHz, rounded up: what an engine nobody told its host's block length allows for.
    static constexpr double kLongestBlockSeconds = 0.2;

    // `ahead` is how many beats past the last block's prediction the host now is; `bpm` and `blockSeconds` are the
    // tempo and length of the host's block. Once a block, or for each slice a plug-in cuts it into: every slice with
    // the whole block's length, which is what a tempo that moves inside it is spread over.
    bool moved(double ahead, double bpm, double blockSeconds) noexcept HBA_NONBLOCKING {
        // The prediction holds the tempo a block starts at, and a host adds up one that moves inside it: the block
        // ends somewhere between where the two tempos lead. The last block, that is, whatever this one's length.
        const double drift = bpm_ > 0.0 ? (bpm - bpm_) / 60.0 * seconds_ : 0.0;
        bpm_ = bpm;
        seconds_ = blockSeconds;
        return ahead < std::min(drift, 0.0) - kBackBeats || ahead > std::max(drift, 0.0) + kAheadBeats;
    }

  private:
    double bpm_ = 0.0, seconds_ = 0.0;
};

} // namespace hba::dsp
