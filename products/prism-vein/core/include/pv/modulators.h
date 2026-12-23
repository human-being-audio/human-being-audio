// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Prism Vein's four Motion modulators, on the studio's shared Motion (hba/core/motion.h, hba/dsp/lane_math.h): a
// length in note values with a feel, a stepped speed, swing and phase, the nine lane shapes (a drawn curve among
// them), and the lane modes (Sync to the host; Retrig and Envelope from each hit: a MIDI note, or a transient the
// shield hears; Free and Free R in Hz). The engine plays them and the editor draws them from these functions.
#pragma once

#include "pv/modulation.h"
#include "pv/params.h"

#include <hba/core/lane_params.h>
#include <hba/core/motion.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <array>

namespace pv {

static_assert(hba::core::numbersLaneFields<ModField>(), "Prism Vein's ModField order must match hba::core::LaneField");

using ModCurves = std::array<hba::dsp::Curve, kModCount>;

// The drawn curves a new Prism Vein starts with: a sine, a triangle, a ramp up and a ramp down.
ModCurves defaultModCurves() noexcept;

struct Motion {
    using Matrix = pv::Matrix;
    static constexpr int count = kModCount;
    static constexpr auto& rates = kModRateQuarters;
    using Field = ModField;
    static constexpr ModSource source(int mod) noexcept { return modulatorSource(mod); }
};

using ModConfigs = hba::core::ModConfigs<Motion>;

// The modulators as shared lanes, from the parameters (as set, or as the routes move them).
inline ModConfigs modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    return hba::core::modConfigs<Motion>(params);
}

// A modulator's time as played (what the editor draws its grid, timeline and playhead from).
inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept HBA_NONBLOCKING {
    return hba::core::modTime<Motion>(params, mod);
}

// The matrix's first pass, as the engine runs it every control tick: the routes (with the modulators' previous sends
// already in `sources`) move the modulators' own settings (phase, depth, rate, sustain, speed, swing); then each
// modulator's send at `clock` replaces its source in `sources`. Returns the modulators as they played.
inline ModConfigs runModulators(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                const hba::dsp::LaneClock& clock, ModSourceValues& sources,
                                hba::core::ModPlayback<Motion>& playback) noexcept HBA_NONBLOCKING {
    return hba::core::runModulators<Motion>(params, routes, curves, clock, sources, &playback);
}

} // namespace pv
