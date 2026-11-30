// SPDX-License-Identifier: AGPL-3.0-or-later
// Closed forms for the Spiral partial bank and the Risset gate, so the per-sample path does no pow and
// no log. Each is an algebraic rewrite of a direct form (given below as "Direct form") and agrees with it
// to double rounding; tests/engine/EngineTests.cpp checks them against those forms.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace tg::spiral {

inline constexpr double kLog2BellMinHz = 6.022367813028454;        // log2(65)
inline constexpr double kLog2BellMaxHz = 12.228818690495881;       // log2(4800)
inline constexpr double kLog2A4Hz = 8.78135971352466;              // log2(440)
inline constexpr double kLog2A4OverSubCentre = 3.0809199953835673; // log2(440 / 52)

// log2 of the bell centre the Spiral bank plays: the Bell Center (as log2 Hz, taken once per control
// tick) moved 0.75 octave per octave of the root's shift, held to 65..4800 Hz.
// Direct form: log2(clamp(bellHz * 2^(0.75 octaveShift), 65, 4800)).
inline double effectiveBellLog2(double bellLog2, double octaveShift) noexcept HBA_NONBLOCKING {
    return std::clamp(bellLog2 + 0.75 * octaveShift, kLog2BellMinHz, kLog2BellMaxHz);
}

// That bell centre in spiral ratio steps above the bank's floor note.
// Direct form: clamp(12 log2(effHz / max(12, midiToHz(floorMidi))) / ratioSemi, 0.75, 6.25); the floor note
// is never below MIDI 12 (16.35 Hz), so the max() never acts.
inline double bellCentreSteps(double effBellLog2, double floorMidi, double ratioSemi) noexcept HBA_NONBLOCKING {
    const double floorLog2 = (floorMidi - 69.0) / 12.0 + kLog2A4Hz;
    return std::clamp(12.0 * (effBellLog2 - floorLog2) / ratioSemi, 0.75, 6.25);
}

// The Sub-Anchor floor's weight for a partial at `midi`, sounding at `hz` (the same pitch, clamped to
// the oscillator range). Inside 18..180 Hz the clamp has not acted, so log2(hz / 52) comes from the
// note number. Direct form: exp(-0.5 (log2(hz / 52) / 0.44)^2) inside 18..180 Hz, else 0.
inline double subAnchorWeightAtMidi(double midi, double hz) noexcept HBA_NONBLOCKING {
    if (hz < 18.0 || hz > 180.0)
        return 0.0;
    const double logDist = (midi - 69.0) / 12.0 + kLog2A4OverSubCentre;
    return std::exp(-0.5 * (logDist / 0.44) * (logDist / 0.44));
}

// The Risset accelerando gate's pulse (0..1) at bar phase p: a 4x and an 8x pulse train on an
// exponentially warped bar, crossfaded with equal power. The 8x train is the 4x one's double angle
// (cos 2x = 2 cos^2 x - 1), and the crossfade weights sin^2(pi (p + 1) / 2) and sin^2(pi p / 2) sum
// to one, so neither a second pow and cos nor the normalising division is needed.
inline double rissetPulse(double p) noexcept HBA_NONBLOCKING {
    constexpr double kInvLn2 = 1.4426950408889634;
    const double warp = (std::exp2(p) - 1.0) * kInvLn2;
    const double c4 = std::cos(hba::dsp::kTwoPi * 4.0 * warp);
    const double pulseA = 0.5 + 0.5 * c4;
    const double pulseB = c4 * c4;
    const double s = std::sin(0.5 * hba::dsp::kPi * p);
    const double weightB = s * s;
    return (1.0 - weightB) * pulseA + weightB * pulseB;
}

} // namespace tg::spiral
