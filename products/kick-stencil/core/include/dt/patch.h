// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "dt/modulation.h"
#include "dt/modulators.h"
#include "dt/pattern.h"

#include <hba/dsp/envelope_curve.h>

namespace dt {

// Everything a kick plays besides its parameters: its pitch and amplitude curves, the kit and pattern, the
// modulation routes and the modulators' drawn curves.
struct Patch {
    hba::dsp::EnvelopeCurve pitchCurve = hba::dsp::defaultKickPitchCurve();
    hba::dsp::EnvelopeCurve ampCurve = hba::dsp::defaultKickAmpCurve();
    ComposePattern pattern = defaultComposePattern();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();

    friend bool operator==(const Patch&, const Patch&) = default;
};

} // namespace dt
