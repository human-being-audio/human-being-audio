// SPDX-License-Identifier: GPL-3.0-or-later
// The points an editor's picture of a filter response is drawn with, and where each one reads a comb: its teeth stand
// closer than the points towards the top of a log axis and are narrower, so a point read at its own frequency misses
// their height.
#pragma once

#include "control.h"
#include "nonblocking.h"

#include <algorithm>
#include <cmath>

namespace hba::dsp {

inline constexpr int kPicturePoints = 512;

// What separates two of the points, as a ratio of frequencies, on a log axis from lowHz to highHz.
inline double pictureStep(double lowHz, double highHz, int points = kPicturePoints) noexcept HBA_NONBLOCKING {
    return std::pow(highHz / lowHz, 1.0 / (points - 1));
}

// Where a point reads a response: at a crest or a trough of a comb, or at its own frequency.
struct PictureRead {
    enum class At { itself, crest, trough };
    double hz = 0.0;
    At at = At::itself;
};

// The read of the point at `hz` of a comb whose loop comes round there at `phase`, which moves by `turn` a Hz (both in
// radians, the feedback's sign included): the crest of the tooth the point covers. Where the teeth stand closer than
// two points, one point reads a crest and the next a trough, which keeps the comb's full height in the picture.
inline PictureRead pictureComb(double hz, double step, double phase, double turn) noexcept HBA_NONBLOCKING {
    const bool close = kTwoPi / std::abs(turn) < 2.0 * hz * (step - 1.0);
    const bool trough = close && std::lround(std::log(hz) / std::log(step)) % 2 != 0;
    const double at = hz - std::remainder(phase - (trough ? kPi : 0.0), kTwoPi) / turn;
    const double reach = close ? step : std::sqrt(step);
    if (at <= hz / reach || at >= hz * reach)
        return {hz, PictureRead::At::itself};
    return {at, trough ? PictureRead::At::trough : PictureRead::At::crest};
}

// What a picture shows of two filters together, given the gain where each of them is read.
inline double picturedTogether(PictureRead read1, double gain1, PictureRead read2,
                               double gain2) noexcept HBA_NONBLOCKING {
    if (read1.at == PictureRead::At::itself)
        return gain2;
    if (read2.at == PictureRead::At::itself)
        return gain1;
    const bool troughs = read1.at == PictureRead::At::trough && read2.at == PictureRead::At::trough;
    return troughs ? std::min(gain1, gain2) : std::max(gain1, gain2);
}

} // namespace hba::dsp
