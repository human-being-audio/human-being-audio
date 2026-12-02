// SPDX-License-Identifier: AGPL-3.0-or-later
// Where along the manifold's own cycle a picture draws: the loop's phase on the Spiral (where its partials are),
// the morph through the scenes on the Copedent and Möbius. The stage's field is drawn across this position and its
// playhead sits at the engine's (TelemetrySnapshot::barPhase or morphPos); tests/ui/UiTruthTests.cpp holds the
// lines drawn there to the ones the engine plays.
#pragma once

#include "tg/manifold.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace tg::ui {

inline manifold::Position positionAlong(const Params& played, double rootMidi, double x) {
    manifold::Position p;
    p.rootMidi = rootMidi;
    if (manifold::modeOf(played) == Mode::spiral) {
        // The bank's partials are frac((k + spiralPos) / 7) * 7 steps up: the same set for spiralPos and spiralPos
        // plus whole cycles, so the loop's phase alone places them.
        p.barPhase = x - std::floor(x);
        switch (static_cast<SpiralDir>(played.choice(ParamId::spiralDir))) {
        case SpiralDir::rise:
            p.spiralPos = p.barPhase;
            break;
        case SpiralDir::fall:
            p.spiralPos = -p.barPhase;
            break;
        case SpiralDir::pendulum:
            p.spiralPos = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * p.barPhase);
            break;
        }
    } else {
        p.morph = manifold::modeOf(played) == Mode::mobius ? x - std::floor(x) : std::clamp(x, 0.0, 1.0);
    }
    return p;
}

// The Bell Center that puts the Spiral's bell peak at `peakHz` for the root played: the bank moves Bell Center 0.75
// octave per octave of the root from the second, and holds its centre 0.75..6.25 steps above its floor (a peak asked
// for outside that lands at its edge). What the bell's handle stores.
inline double bellCenterForPeak(const Params& played, double rootMidi, double peakHz) {
    const double ratio = manifold::ratioSemitones(played);
    const double floor = manifold::spiralFloorMidi(rootMidi);
    const double octaveShift = std::clamp((rootMidi - (24.0 + floor)) / 12.0, -2.0, 2.5);
    const double peakMidi = 69.0 + 12.0 * std::log2(std::max(peakHz, 1.0) / 440.0);
    const double centre = std::clamp((peakMidi - floor) / ratio, 0.75, 6.25);
    const double effLog2 = (floor + centre * ratio - 69.0) / 12.0 + manifold::kLog2A4Hz;
    return std::exp2(effLog2 - 0.75 * octaveShift);
}

} // namespace tg::ui
