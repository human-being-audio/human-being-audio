// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Torus Glide's four Motion modulators, on the studio's shared Motion (hba/core/motion.h, hba/dsp/lane_math.h): a
// length in note values with a feel, a stepped speed, swing and phase, the nine lane shapes (a drawn curve among
// them), and the lane modes (Sync to the host, Retrig from each note, Envelope once from the note with Sustain and
// Loop, Free and Free R in Hz). The engine plays them and the editor draws them from these functions.
#pragma once

#include "tg/modulation.h"
#include "tg/params.h"

#include <hba/core/lane_params.h>
#include <hba/core/motion.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <array>

namespace tg {

static_assert(hba::core::numbersLaneFields<ModField>(), "Torus Glide's ModField order must match hba::core::LaneField");

using ModCurves = std::array<hba::dsp::Curve, kModCount>;

// The drawn curves a new Torus Glide starts with: Mod 1 a 4-bar ramp (held at its top for its last 0.5%), Mod 2 a
// smooth triangle, Mod 3 and 4 a sine.
hba::dsp::Curve rampUpCurve() noexcept;
hba::dsp::Curve triangleCurve() noexcept;
ModCurves defaultModCurves() noexcept;

struct Motion {
    using Matrix = tg::Matrix;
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
// Its phase (0..1) and what it sends (its shape times its depth, -1..1) at `clock`: hostPpq the host's position,
// notePpq and noteSec the time since the note that opened the gate, freeSec a free-running clock, releasePpq the
// note time of its release (-1 while held), seed the note count (Drift's per-note walk).
inline double modPhase(const Params& params, int mod, const hba::dsp::LaneClock& clock) noexcept HBA_NONBLOCKING {
    return hba::dsp::resolveLanePhase(modConfigs(params), mod, clock);
}
inline double modSend(const Params& params, const ModCurves& curves, int mod,
                      const hba::dsp::LaneClock& clock) noexcept HBA_NONBLOCKING {
    return hba::dsp::evaluateLaneSend(modConfigs(params), curves, mod, clock, 1.0);
}

// The matrix's first pass, as the engine runs it every control tick: the routes (with the modulators' previous sends
// already in `sources`) move the modulators' own settings (phase, depth, rate, sustain, speed, swing); then each
// modulator's send at `clock` replaces its source in `sources`. Returns the modulators as they played.
inline ModConfigs runModulators(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                const hba::dsp::LaneClock& clock, ModSourceValues& sources,
                                hba::core::ModPlayback<Motion>& playback) noexcept HBA_NONBLOCKING {
    return hba::core::runModulators<Motion>(params, routes, curves, clock, sources, &playback);
}

} // namespace tg
