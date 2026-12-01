// SPDX-License-Identifier: AGPL-3.0-or-later
// Lineage's six unified modulators, reading the shared lane timing in hba/dsp/lane_math.h.
#pragma once

#include "ln/curve.h"
#include "ln/params.h"

#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace ln {

using hba::dsp::kLaneStepsPerCycle;
using hba::dsp::LaneClock;
using hba::dsp::laneHash;
using hba::dsp::laneModeIsFree;
using hba::dsp::lanePhase;
using hba::dsp::lanePhaseHz;
using hba::dsp::laneStepValue;

inline double modShapeValue(ModShape shape, double phase, int mod) noexcept HBA_NONBLOCKING {
    if (shape == ModShape::drift)
        return hba::dsp::laneDrift(phase, mod, 0);
    return hba::dsp::laneWaveform(static_cast<hba::dsp::LaneWaveform>(shape), phase, mod);
}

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

inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneTime(modConfigs(params), mod);
}
inline int modLeader(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneSource(modConfigs(params), mod);
}
inline double modLengthQuarters(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneLengthQuarters(modConfigs(params), mod);
}
inline ModMode modEffectiveMode(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneMode(modConfigs(params), mod);
}
inline bool modUsesFreeClock(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneUsesFreeClock(modConfigs(params), mod);
}
inline double modRateHz(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneRateHz(modConfigs(params), mod);
}
inline double modPhase(const Params& params, int mod, const LaneClock& clock) noexcept {
    return hba::dsp::resolveLanePhase(modConfigs(params), mod, clock);
}
inline double modOutput(const Params& params, const ModCurves& curves, int mod, const LaneClock& clock) noexcept {
    return hba::dsp::evaluateLaneOutput(modConfigs(params), curves, mod, clock);
}
inline double modSend(const Params& params, const ModCurves& curves, int mod, const LaneClock& clock) noexcept {
    return hba::dsp::evaluateLaneSend(modConfigs(params), curves, mod, clock,
                                      static_cast<double>(params[ParamId::motion]));
}

} // namespace ln
