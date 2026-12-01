// The six modulators: what each plays, read from the parameters. The engine plays them and the interface
// draws them, so both read this one definition (and the shared lane machinery in hba/dsp/lane_math.h).
#pragma once

#include "tf/curve.h"
#include "tf/params.h"

#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace tf {

using hba::dsp::kLaneStepsPerCycle;
using hba::dsp::LaneClock;
using hba::dsp::laneHash;
using hba::dsp::laneModeIsFree;
using hba::dsp::lanePhase;
using hba::dsp::lanePhaseHz;
using hba::dsp::laneStepValue;

// A built-in shape's value in -1..1 at `phase` (0..1): sine and triangle start at 0 going up, the square is
// high for the first half. Drift's value depends on whole cycles too: here it is its first cycle.
inline double modShapeValue(ModShape shape, double phase, int mod) noexcept HBA_NONBLOCKING {
    if (shape == ModShape::drift)
        return hba::dsp::laneDrift(phase, mod, 0);
    return hba::dsp::laneWaveform(static_cast<hba::dsp::LaneWaveform>(shape), phase, mod);
}

// The modulators' drawn curves, played when a modulator's shape is Custom.
using ModCurves = std::array<Curve, kModCount>;

inline ModCurves defaultModCurves() noexcept {
    ModCurves curves;
    curves.fill(curves::sine());
    return curves;
}

using ModConfigs = std::array<hba::dsp::LaneConfig, kModCount>;

inline ModConfigs modConfigs(const Params& params) noexcept {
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
        cfg.feel = std::clamp(params.choice(modParam(i, ModField::feel)), 0,
                              static_cast<int>(hba::dsp::kLaneFeelFactors.size()) - 1);
        cfg.speed = static_cast<double>(params[modParam(i, ModField::speed)]);
        cfg.swing = static_cast<double>(params[modParam(i, ModField::swing)]);
    }
    return mods;
}

// Everything about when `mod` plays, as set (no routes): its mode, its cycle as played and the straight
// length its shape is drawn on, the speed step, feel, swing, phase and sustain. What the editor draws its grid,
// playhead and timeline from; the engine reports the same as it plays it (ModulationState::modTime).
inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneTime(modConfigs(params), mod);
}

// The modulator whose shape, curve and rate `mod` plays: itself, or the one it follows. Chains are followed
// to their end; a loop falls back to the modulator itself.
inline int modLeader(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneSource(modConfigs(params), mod);
}

// One cycle of `mod` in quarter notes as it plays: its own rate stretched by its feel and read at its speed,
// or its leader's divided by the ratio (x2 runs twice as fast as the leader) and its own speed.
inline double modLengthQuarters(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneLengthQuarters(modConfigs(params), mod);
}

// The timing mode `mod` runs in. A follower runs in its leader's clock domain (tempo or Hz), and takes its
// leader's mode when the leader restarts on notes, so linked modulators stay locked.
inline ModMode modEffectiveMode(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneMode(modConfigs(params), mod);
}

inline bool modUsesFreeClock(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneUsesFreeClock(modConfigs(params), mod);
}

// Cycles per second of a free-running modulator (or a follower of one, at its ratio).
inline double modRateHz(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneRateHz(modConfigs(params), mod);
}

inline double modPhase(const Params& params, int mod, const LaneClock& clock) noexcept {
    return hba::dsp::resolveLanePhase(modConfigs(params), mod, clock);
}

// The modulator's shape in -1..1 at `clock`.
inline double modOutput(const Params& params, const ModCurves& curves, int mod, const LaneClock& clock) noexcept {
    return hba::dsp::evaluateLaneOutput(modConfigs(params), curves, mod, clock);
}

// What the modulator sends its routes, in -1..1: its shape times its depth times Motion, or zero when off.
inline double modSend(const Params& params, const ModCurves& curves, int mod, const LaneClock& clock) noexcept {
    return hba::dsp::evaluateLaneSend(modConfigs(params), curves, mod, clock,
                                      static_cast<double>(params[ParamId::motion]));
}

} // namespace tf
