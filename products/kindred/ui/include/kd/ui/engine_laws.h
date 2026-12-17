// SPDX-License-Identifier: AGPL-3.0-or-later
// The sample engines' laws the Engine tab draws by, each the engine's own: how far apart in the sound Granular's taps
// read and how loud each is (hba/dsp/grain_law.h), and what Spectral's Sift, Low and High leave
// (hba/dsp/spectral_law.h).
#pragma once

#include <hba/dsp/grain_law.h>
#include <hba/dsp/spectral_law.h>

namespace kd::ui::laws {

// Seconds of the file between one tap's reads and the next tap's, at Spacing 0..1: the same at every grain size.
inline double tapSeconds(double spacing, double /*sizeSeconds*/) { return hba::dsp::grainTapOffset(1, spacing, 1.0); }
// Tap k's level against the head's own.
inline double tapGain(int tap) { return hba::dsp::grainTapGain(tap); }
// What Sift leaves of a bin `dbUnderLoudest` under its frame's loudest, and what Low and High leave of `hz`.
inline double siftGain(double dbUnderLoudest, double sift) { return hba::dsp::spectralSiftGain(dbUnderLoudest, sift); }
inline double bandGain(double hz, double low, double high) { return hba::dsp::spectralBandGain(hz, low, high); }

} // namespace kd::ui::laws
