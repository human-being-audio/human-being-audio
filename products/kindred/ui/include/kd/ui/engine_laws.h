// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The sample engines' laws the Engine tab draws by, each the engine's own: how far apart in the sound Granular's taps
// read, how loud each is, how much of the sound a grain reads and its window (hba/dsp/grain_law.h), and what
// Spectral's Sift, Low, High and Comb leave (hba/dsp/spectral_law.h).
#pragma once

#include <hba/dsp/grain_law.h>
#include <hba/dsp/spectral_law.h>

#include <algorithm>

namespace kd::ui::laws {

// Seconds of the file between one tap's reads and the next tap's, at Spacing 0..1: the same at every grain size.
inline double tapSeconds(double spacing, double /*sizeSeconds*/) { return hba::dsp::grainTapOffset(1, spacing, 1.0); }
// Tap k's level against the head's own.
inline double tapGain(int tap) { return hba::dsp::grainTapGain(tap); }
// Seconds of the sound a grain `sizeSeconds` long reads at `pitch`: a pad's file plays at the output's rate, so the
// rate the law is asked at cancels.
inline double grainSeconds(double sizeSeconds, double pitch) {
    constexpr double rate = 48000.0;
    return hba::dsp::grainLength(sizeSeconds * 1000.0, rate, pitch, rate) * pitch / rate;
}
// A grain's window at `x` along it for Taper's index.
inline double grainWindow(int taper, double x) {
    const int last = hba::dsp::kGrainTaperCount - 1;
    return hba::dsp::GrainWindows::exact(static_cast<hba::dsp::GrainTaper>(std::clamp(taper, 0, last)), x);
}
// What Sift leaves of a bin `dbUnderLoudest` under its frame's loudest, and what Low and High leave of `hz`.
inline double siftGain(double dbUnderLoudest, double sift) { return hba::dsp::spectralSiftGain(dbUnderLoudest, sift); }
inline double bandGain(double hz, double low, double high) { return hba::dsp::spectralBandGain(hz, low, high); }
// Comb's root is middle C moved by the pad's Tune, as the engine's is for a sound with no pitch of its own.
inline double combGain(double hz, double comb, double pitch) {
    return hba::dsp::spectralCombGain(hz, hba::dsp::kSpectralCombRootHz * pitch, comb);
}

} // namespace kd::ui::laws
