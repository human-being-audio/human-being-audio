// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kick Stencil's three modulators, read from the parameters: Env 1 and Env 2 (drawn one-shot curves restarted by
// every hit, an hba::dsp lane in 1-Shot mode) and the LFO (an hba::dsp lane in Sync, Retrig, Free or Free R).
// The engine plays them and the editor draws them from these functions.
#pragma once

#include "dt/params.h"

#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dt {

inline constexpr int kModulatorCount = 3;
enum class Modulator : std::uint8_t { env1 = 0, env2 = 1, lfo = 2 };
inline constexpr std::array<std::string_view, kModulatorCount> kModulatorNames{"Env 1", "Env 2", "LFO"};

// The modulators' drawn curves: the two envelopes always play theirs; the LFO plays its own when its shape is
// Custom.
using ModCurves = std::array<hba::dsp::Curve, kModulatorCount>;

ModCurves defaultModCurves() noexcept;

// An envelope's position in its one shot, 0..1, `seconds` after the hit: the shared 1-Shot lane phase over
// the envelope's time, which holds at its end.
inline double envPhase(double seconds, double timeMs) noexcept HBA_NONBLOCKING {
    hba::dsp::LaneConfig cfg;
    cfg.mode = hba::dsp::LaneMode::oneShot;
    hba::dsp::LaneClock clock;
    clock.notePpq = std::max(0.0, seconds);
    return hba::dsp::laneOneShotPhase(cfg, std::max(1.0e-3, timeMs * 1.0e-3), clock);
}

constexpr ParamId envTimeParam(int env) noexcept { return env == 0 ? ParamId::env1Time : ParamId::env2Time; }
constexpr ParamId envDepthParam(int env) noexcept { return env == 0 ? ParamId::env1Depth : ParamId::env2Depth; }

// What envelope `env` (0 or 1) sends `seconds` after a hit: its curve times its depth.
inline double envSend(const Params& params, const ModCurves& curves, int env, double seconds) noexcept HBA_NONBLOCKING {
    const double phase = envPhase(seconds, static_cast<double>(params[envTimeParam(env)]));
    // Played once: held at its first point before it and its last after it (it does not wrap to its start).
    return static_cast<double>(hba::dsp::evaluateOneShot(curves[static_cast<std::size_t>(env)], phase)) *
           static_cast<double>(params[envDepthParam(env)]);
}

// The LFO's mode choices as shared lane modes.
inline constexpr std::array<hba::dsp::LaneMode, 4> kLfoModes{
    hba::dsp::LaneMode::sync, hba::dsp::LaneMode::retrig, hba::dsp::LaneMode::freeRun, hba::dsp::LaneMode::freeRetrig};

// The LFO as a shared lane.
inline hba::dsp::LaneConfig lfoConfig(const Params& params) noexcept HBA_NONBLOCKING {
    hba::dsp::LaneConfig cfg;
    cfg.on = true;
    cfg.rateIndex = params.choice(ParamId::lfoRate);
    cfg.phaseDeg = static_cast<double>(params[ParamId::lfoPhase]);
    cfg.depth = static_cast<double>(params[ParamId::lfoDepth]);
    cfg.shape = params.choice(ParamId::lfoShape);
    cfg.mode = kLfoModes[static_cast<std::size_t>(params.choice(ParamId::lfoMode))];
    cfg.hz = static_cast<double>(params[ParamId::lfoHz]);
    cfg.rates = kLfoRateQuarters;
    return cfg;
}

// The LFO's phase (0..1) and what it sends (its shape times its depth) at `clock`: hostPpq the host position,
// notePpq and noteSec the time since the newest hit, freeSec a free-running clock.
inline double lfoPhase(const Params& params, const hba::dsp::LaneClock& clock) noexcept HBA_NONBLOCKING {
    const std::array<hba::dsp::LaneConfig, 1> lanes{lfoConfig(params)};
    return hba::dsp::resolveLanePhase(lanes, 0, clock);
}
inline double lfoSend(const Params& params, const hba::dsp::Curve& curve,
                      const hba::dsp::LaneClock& clock) noexcept HBA_NONBLOCKING {
    const std::array<hba::dsp::LaneConfig, 1> lanes{lfoConfig(params)};
    const std::array<hba::dsp::Curve, 1> curves{curve};
    return hba::dsp::evaluateLaneSend(lanes, curves, 0, clock, 1.0);
}

// What the LFO sends at a hit's first sample, where that is known before the hit: Retrig and Free R restart there,
// at their phase offset (what the engine reads at the hit); Sync and Free run on the host's position or a free
// clock, which only the hit itself sees, and Drift starts each hit at a level of its own (seeded by the hit, like
// Random): 0.
inline double lfoAtHit(const Params& params, const hba::dsp::Curve& curve) noexcept HBA_NONBLOCKING {
    const auto mode = static_cast<LfoMode>(params.choice(ParamId::lfoMode));
    if (mode != LfoMode::retrig && mode != LfoMode::freeRetrig)
        return 0.0;
    if (params.choice(ParamId::lfoShape) == static_cast<int>(hba::dsp::LaneWaveform::drift))
        return 0.0;
    return lfoSend(params, curve, hba::dsp::LaneClock{});
}

} // namespace dt
