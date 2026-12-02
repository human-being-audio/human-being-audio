// SPDX-License-Identifier: GPL-3.0-or-later
// Livecut Redux's two Motion modulators, on the shared lane timing (hba/dsp/lane_math.h): a length in note values
// with a feel, a stepped speed, swing and phase, the nine lane shapes (a drawn curve among them), and the lane modes.
// For an effect the "note" a lane restarts from is the phrase: Sync follows the host, Retrig restarts at every
// phrase, Envelope runs once from each, Free and Free R run in Hz (Free R from each phrase).
//
// Where the routes read them: every source is taken at the start of each block of cuts, at the block's own place
// on the host's timeline (blockSources), so a modulator in Sync mode moves a procedure's settings in step with the
// bar, the same in every pass and in every buffer size, and the editor's forecast of a phrase reads exactly what
// the engine will.
#pragma once

#include "lc/modulation.h"
#include "lc/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace lc {

using ModCurves = std::array<hba::dsp::Curve, kModCount>;
using ModConfigs = std::array<hba::dsp::LaneConfig, kModCount>;

// The drawn curves a new Livecut starts with: a smooth triangle for both.
hba::dsp::Curve triangleCurve() noexcept;
ModCurves defaultModCurves() noexcept;

// The modulators as shared lanes, from the parameters (as set, or as the routes move them).
inline ModConfigs modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    ModConfigs mods{};
    for (int i = 0; i < kModCount; ++i) {
        auto& cfg = mods[static_cast<std::size_t>(i)];
        cfg.on = params.flag(modParam(i, ModField::on));
        cfg.rateIndex = params.choice(modParam(i, ModField::rate));
        cfg.phaseDeg = static_cast<double>(params[modParam(i, ModField::phase)]);
        cfg.depth = static_cast<double>(params[modParam(i, ModField::depth)]);
        cfg.shape = std::clamp(params.choice(modParam(i, ModField::shape)), 0, static_cast<int>(ModShape::adsr));
        cfg.mode = static_cast<ModMode>(
            std::clamp(params.choice(modParam(i, ModField::mode)), 0, static_cast<int>(ModMode::freeRetrig)));
        cfg.hz = static_cast<double>(params[modParam(i, ModField::hz)]);
        cfg.sustain = static_cast<double>(params[modParam(i, ModField::sustain)]);
        cfg.loop = params.flag(modParam(i, ModField::loop));
        cfg.rates = kModRateQuarters;
        cfg.feel = params.choice(modParam(i, ModField::feel));
        cfg.speed = static_cast<double>(params[modParam(i, ModField::speed)]);
        cfg.swing = static_cast<double>(params[modParam(i, ModField::swing)]);
    }
    return mods;
}

// The modulators as they play: their own settings (phase, depth, rate, sustain, speed, swing) moved by the routes
// for `sources` (the sources as they stand, the modulators' previous sends included).
inline ModConfigs liveModConfigs(const Params& params, const ModRoutes& routes,
                                 const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    ModConfigs live = modConfigs(params);
    const auto sums = modSums(routes, sources);
    const auto moved = [&](ParamId id) noexcept HBA_NONBLOCKING {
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
    return live;
}

// A modulator's time as played (what the editor draws its grid, timeline and playhead from).
inline hba::dsp::LaneTime modTime(const ModConfigs& mods, int mod) noexcept HBA_NONBLOCKING {
    return hba::dsp::resolveLaneTime(mods, mod);
}

// Where a modulator's clocks stand: the host's position, the time since the phrase began (in quarter notes and in
// seconds), a free-running clock, and the phrase's bar (Drift's walk varies from phrase to phrase).
struct PhraseClock {
    double hostPpq = 0.0;
    double phrasePpq = 0.0;
    double phraseSec = 0.0;
    double freeSec = 0.0;
    std::int64_t phraseBar = 0;
};
inline hba::dsp::LaneClock laneClock(const PhraseClock& at) noexcept HBA_NONBLOCKING {
    hba::dsp::LaneClock clock;
    clock.hostPpq = at.hostPpq;
    clock.notePpq = at.phrasePpq;
    clock.noteSec = at.phraseSec;
    clock.freeSec = at.freeSec;
    clock.releasePpq = -1.0;
    clock.seed = static_cast<std::uint32_t>(at.phraseBar);
    return clock;
}

// What a modulator sends at `at` (its shape times its depth, -1..1), 0 while it is off.
inline double modSend(const ModConfigs& mods, const ModCurves& curves, int mod,
                      const PhraseClock& at) noexcept HBA_NONBLOCKING {
    if (!mods[static_cast<std::size_t>(mod)].on)
        return 0.0;
    return hba::dsp::evaluateLaneSend(mods, curves, mod, laneClock(at), 1.0);
}
inline double modPhase(const ModConfigs& mods, int mod, const PhraseClock& at) noexcept HBA_NONBLOCKING {
    return hba::dsp::resolveLanePhase(mods, mod, laneClock(at));
}

// Where a block of cuts starts, as the routes read it.
struct BlockPoint {
    PhraseClock clock;        // the block's start on each clock (its unswung place on the host's timeline)
    double phraseShare = 0.0; // how far through its phrase it starts, 0..1
    std::uint32_t seed = 1;   // the Seed parameter
};

// Every source at a block's start: the Motion modulators (`mods`, as they play now) at its place, Phrase and Random
// for its phrase, the performer's sources and the macros as they stand (`live`).
inline ModSourceValues blockSources(const ModConfigs& mods, const ModCurves& curves, const BlockPoint& at,
                                    const ModSourceValues& live) noexcept HBA_NONBLOCKING {
    ModSourceValues sources = live;
    for (int m = 0; m < kModCount; ++m)
        sources[static_cast<std::size_t>(modulatorSource(m))] = modSend(mods, curves, m, at.clock);
    sources[static_cast<std::size_t>(ModSource::phrase)] = std::clamp(at.phraseShare, 0.0, 1.0);
    sources[static_cast<std::size_t>(ModSource::random)] = phraseRandomLevel(at.seed, at.clock.phraseBar);
    return sources;
}

// The parameters a block of cuts plays: its hit-timed destinations moved by the routes for `sources`.
inline Params blockParams(const Params& params, const ModRoutes& routes,
                          const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    return applySums(params, modSums(routes, sources), ModTiming::hit);
}

} // namespace lc
