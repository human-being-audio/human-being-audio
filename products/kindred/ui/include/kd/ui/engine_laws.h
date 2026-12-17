// SPDX-License-Identifier: AGPL-3.0-or-later
// The sample engines' laws the Engine tab draws by: how far apart in the sound Granular's taps read and how loud each
// is, the Granular engine's own (hba/dsp/grain_law.h), and how far under each frame's loudest bin Spectral's Sift
// still keeps a bin, a stand-in with the engine's range until Spectral's law header gives the function it runs.
#pragma once

#include <hba/dsp/grain_law.h>

#include <algorithm>

namespace kd::ui::laws {

// Seconds of the file between one tap's reads and the next tap's, at Spacing 0..1: the same at every grain size.
inline double tapSeconds(double spacing, double /*sizeSeconds*/) { return hba::dsp::grainTapOffset(1, spacing, 1.0); }
// Tap k's level against the head's own.
inline double tapGain(int tap) { return hba::dsp::grainTapGain(tap); }

// dB under a frame's loudest bin that Sift keeps at 0..1: everything at 0, the top 6 dB at 1.
inline double siftWithinDb(double sift) {
    const double s = std::clamp(sift, 0.0, 1.0);
    return s <= 0.0 ? 0.0 : 6.0 + 54.0 * (1.0 - s);
}

} // namespace kd::ui::laws
