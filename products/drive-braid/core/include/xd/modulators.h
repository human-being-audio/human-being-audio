// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Drive Braid's four Motion modulators, on the shared lane timing (hba/dsp/lane_math.h): a length in note values with
// a feel, a stepped speed, swing and phase, the nine lane shapes (a drawn curve among them), and the lane modes (Sync
// to the host, Retrig from each note, Envelope once from the note with Sustain and Loop, Free and Free R in Hz).
// Motion scales what all four send.
#pragma once

#include "xd/modulation.h"
#include "xd/params.h"

#include <hba/core/motion.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace xd {

using Curve = hba::dsp::Curve;
using ModCurves = std::array<Curve, kModCount>;

// The drawn curves a new Drive Braid starts with: a sine each (what a modulator plays until it is drawn on).
ModCurves defaultModCurves() noexcept;

struct Motion {
    using Matrix = xd::Matrix;
    static constexpr int count = kModCount;
    static constexpr auto& rates = kModRateQuarters;
    static constexpr ParamId scale = ParamId::motion;
    using Field = ModField;
    static constexpr ModSource source(int mod) noexcept { return modulatorSource(mod); }
};

using ModConfigs = hba::core::ModConfigs<Motion>;

// The modulators as shared lanes, from the parameters (as set, or as the routes move them).
inline ModConfigs modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    return hba::core::modConfigs<Motion>(params);
}

// A modulator's time as played.
inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept HBA_NONBLOCKING {
    return hba::core::modTime<Motion>(params, mod);
}

// The matrix's first pass, as the engine runs it every control tick: the routes (with the sources' previous values
// in `sources`) move the modulators' own settings (phase, depth, rate, sustain, speed, swing) and Motion; then each
// modulator's send at `clock` (its shape times its depth times Motion) replaces its source in `sources`. Returns the
// modulators as they played; `motion` is Motion as played.
inline ModConfigs runModulators(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                const hba::dsp::LaneClock& clock, ModSourceValues& sources, double& motion,
                                hba::core::ModPlayback<Motion>& playback) noexcept HBA_NONBLOCKING {
    return hba::core::runModulators<Motion>(params, routes, curves, clock, sources, motion, &playback);
}

} // namespace xd
