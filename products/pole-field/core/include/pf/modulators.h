// SPDX-License-Identifier: AGPL-3.0-or-later
// Pole Field's four Motion modulators, on the shared lane timing (hba/dsp/lane_math.h): a length in note values with
// a feel, a stepped speed, swing and phase, the nine lane shapes (a drawn curve among them), and the lane modes (Sync
// to the host, Retrig from each note, Envelope once from the note with Sustain and Loop, Free and Free R in Hz).
// Motion scales what all four send. The engine plays them and the editor draws them from these functions.
#pragma once

#include "pf/modulation.h"
#include "pf/params.h"

#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace pf {

using Curve = hba::dsp::Curve;
using ModCurves = std::array<Curve, kModCount>;

// The drawn curves a new Pole Field starts with: a sine each (what a modulator plays until it is drawn on).
ModCurves defaultModCurves() noexcept;

using ModConfigs = std::array<hba::dsp::LaneConfig, kModCount>;

// The modulators as shared lanes, from the parameters (as set, or as the routes move them).
inline ModConfigs modConfigs(const Params& params) noexcept PF_NONBLOCKING {
    ModConfigs mods{};
    for (int i = 0; i < kModCount; ++i) {
        auto& cfg = mods[static_cast<std::size_t>(i)];
        cfg.on = params.on(modParam(i, ModField::on));
        cfg.rateIndex = params.choice(modParam(i, ModField::rate));
        cfg.phaseDeg = static_cast<double>(params[modParam(i, ModField::phase)]);
        cfg.depth = static_cast<double>(params[modParam(i, ModField::depth)]);
        cfg.shape = std::clamp(params.choice(modParam(i, ModField::shape)), 0, static_cast<int>(ModShape::adsr));
        cfg.follow = params.choice(modParam(i, ModField::follow));
        cfg.ratioIndex = params.choice(modParam(i, ModField::ratio));
        cfg.mode = static_cast<ModMode>(
            std::clamp(params.choice(modParam(i, ModField::mode)), 0, static_cast<int>(ModMode::freeRetrig)));
        cfg.hz = static_cast<double>(params[modParam(i, ModField::hz)]);
        cfg.sustain = static_cast<double>(params[modParam(i, ModField::sustain)]);
        cfg.loop = params.on(modParam(i, ModField::loop));
        cfg.rates = kModRateQuarters;
        cfg.feel = params.choice(modParam(i, ModField::feel));
        cfg.speed = static_cast<double>(params[modParam(i, ModField::speed)]);
        cfg.swing = static_cast<double>(params[modParam(i, ModField::swing)]);
    }
    return mods;
}

// A modulator's time as played (what the editor draws its grid, timeline and playhead from).
inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept PF_NONBLOCKING {
    return hba::dsp::resolveLaneTime(modConfigs(params), mod);
}

// The matrix's first pass, as the engine runs it every control tick: the routes (with the sources' previous values
// in `sources`) move the modulators' own settings (phase, depth, rate, sustain, speed, swing) and Motion; then each
// modulator's send at `clock` (its shape times its depth times Motion) replaces its source in `sources`. Returns the
// modulators as they played; `motion` is Motion as played.
inline ModConfigs runModulators(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                const hba::dsp::LaneClock& clock, ModSourceValues& sources,
                                double& motion) noexcept PF_NONBLOCKING {
    ModConfigs live = modConfigs(params);
    const auto sums = modSums(routes, sources);
    const auto moved = [&](ParamId id) noexcept PF_NONBLOCKING {
        const auto d = modDestFor(id);
        if (!d)
            return static_cast<double>(params[id]);
        return hba::core::applyModulation(modDestInfo(*d), static_cast<double>(params[id]),
                                          sums[static_cast<std::size_t>(*d)]);
    };
    for (int m = 0; m < kModCount; ++m) {
        auto& cfg = live[static_cast<std::size_t>(m)];
        cfg.phaseDeg = hba::dsp::frac(moved(modParam(m, ModField::phase)) / 360.0) * 360.0;
        cfg.depth = moved(modParam(m, ModField::depth));
        cfg.hz = moved(modParam(m, ModField::hz));
        cfg.sustain = moved(modParam(m, ModField::sustain));
        cfg.speed = moved(modParam(m, ModField::speed));
        cfg.swing = moved(modParam(m, ModField::swing));
    }
    motion = moved(ParamId::motion);
    for (int m = 0; m < kModCount; ++m)
        sources[static_cast<std::size_t>(modulatorSource(m))] =
            live[static_cast<std::size_t>(m)].on ? hba::dsp::evaluateLaneSend(live, curves, m, clock, motion) : 0.0;
    return live;
}

} // namespace pf
