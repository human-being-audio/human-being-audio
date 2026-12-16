// SPDX-License-Identifier: AGPL-3.0-or-later
// The sample engines' laws the Engine tab draws by: how far apart in the sound Granular's taps read, and how far under
// each frame's loudest bin Spectral's Sift still keeps a bin. Stand-ins with the engines' ranges until the law headers
// beside the shared engines (hba/dsp) give the functions the engines run; the pictures take whichever is passed.
#pragma once

#include <algorithm>

namespace kd::ui::laws {

// Seconds between one tap's grains and the next tap's, at Spacing 0..1 with grains `sizeSeconds` long.
inline double tapSeconds(double spacing, double /*sizeSeconds*/) { return 0.5 * std::clamp(spacing, 0.0, 1.0); }

// dB under a frame's loudest bin that Sift keeps at 0..1: everything at 0, the top 6 dB at 1.
inline double siftWithinDb(double sift) {
    const double s = std::clamp(sift, 0.0, 1.0);
    return s <= 0.0 ? 0.0 : 6.0 + 54.0 * (1.0 - s);
}

} // namespace kd::ui::laws
