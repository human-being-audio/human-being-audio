// SPDX-License-Identifier: AGPL-3.0-or-later
// Four tempo-locked and free-Hz movement lanes (plus Envelope Follower shape) shared between the engine and interface.
#pragma once

#include "pf/curve.h"
#include "pf/params.h"

#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace pf {

using hba::dsp::kLaneStepsPerCycle;
using hba::dsp::laneHash;
using hba::dsp::laneModeIsFree;
using hba::dsp::lanePhase;
using hba::dsp::lanePhaseHz;
using hba::dsp::laneStepValue;

inline double laneShape(LaneShape shape, double phase, int lane) noexcept HBA_NONBLOCKING {
    if (shape == LaneShape::env)
        return 0.0;
    return hba::dsp::laneWaveform(static_cast<hba::dsp::LaneWaveform>(shape), phase, lane);
}

using LaneCurves = std::array<Curve, kLaneCount>;

inline LaneCurves defaultLaneCurves() noexcept {
    LaneCurves curves;
    curves.fill(curves::sine());
    return curves;
}

using LaneConfigs = std::array<hba::dsp::LaneConfig, kLaneCount>;

inline LaneConfigs extractLaneConfigs(const Params& params) noexcept {
    LaneConfigs lanes{};
    for (int i = 0; i < kLaneCount; ++i) {
        auto& cfg = lanes[static_cast<std::size_t>(i)];
        cfg.on = params.on(laneParam(i, LaneField::on));
        cfg.rateIndex = params.choice(laneParam(i, LaneField::rate));
        cfg.phaseDeg = static_cast<double>(params[laneParam(i, LaneField::phase)]);
        cfg.depth = static_cast<double>(params[laneParam(i, LaneField::depth)]);
        cfg.shape = params.choice(laneParam(i, LaneField::shape));
        cfg.follow = params.choice(laneParam(i, LaneField::follow));
        cfg.ratioIndex = params.choice(laneParam(i, LaneField::ratio));
        cfg.mode = static_cast<LaneMode>(
            std::clamp(params.choice(laneParam(i, LaneField::mode)), 0, static_cast<int>(LaneMode::freeRetrig)));
        cfg.hz = static_cast<double>(params[laneParam(i, LaneField::hz)]);
    }
    return lanes;
}

inline int laneSource(const Params& params, int lane) noexcept {
    return hba::dsp::resolveLaneSource(extractLaneConfigs(params), lane);
}

inline LaneShape laneEffectiveShape(const Params& params, int lane) noexcept {
    const int source = laneSource(params, lane);
    return static_cast<LaneShape>(
        std::clamp(params.choice(laneParam(source, LaneField::shape)), 0, static_cast<int>(LaneShape::env)));
}

inline LaneMode laneEffectiveMode(const Params& params, int lane) noexcept {
    return hba::dsp::resolveLaneMode(extractLaneConfigs(params), lane);
}

inline bool laneUsesFreeClock(const Params& params, int lane) noexcept {
    return laneEffectiveShape(params, lane) != LaneShape::env &&
           hba::dsp::resolveLaneUsesFreeClock(extractLaneConfigs(params), lane);
}

inline double laneRateHz(const Params& params, int lane) noexcept {
    return hba::dsp::resolveLaneRateHz(extractLaneConfigs(params), lane);
}

inline double lanePhaseFor(const Params& params, int lane, double hostPpq, double notePpq = 0.0, double freeSec = 0.0,
                           double noteSec = 0.0) noexcept {
    return hba::dsp::resolveLanePhase(extractLaneConfigs(params), lane, {hostPpq, notePpq, freeSec, noteSec});
}

// Lane output in [-1, 1] (or the envelope level in [0, 1] for an Env lane) from configs extracted once
// per block, so the engine does not rebuild them for every lane on every sample.
inline double laneOutput(const LaneConfigs& lanes, const LaneCurves& curves, int lane, const hba::dsp::LaneClock& clock,
                         double envValue) noexcept HBA_NONBLOCKING {
    const int source = hba::dsp::resolveLaneSource(lanes, lane);
    const auto shape = static_cast<LaneShape>(
        std::clamp(lanes[static_cast<std::size_t>(source)].shape, 0, static_cast<int>(LaneShape::env)));
    if (shape == LaneShape::env)
        return std::clamp(envValue, 0.0, 1.0);
    return hba::dsp::evaluateLaneOutput(lanes, curves, lane, clock);
}

// Lane send scaled by depth and global Motion (0 when the lane is off), handling the Env shape.
inline double laneSend(const LaneConfigs& lanes, const LaneCurves& curves, int lane, const hba::dsp::LaneClock& clock,
                       double envValue, double motion) noexcept HBA_NONBLOCKING {
    const auto& cfg = lanes[static_cast<std::size_t>(lane)];
    if (!cfg.on)
        return 0.0;
    return laneOutput(lanes, curves, lane, clock, envValue) * cfg.depth * motion;
}

inline double laneOutput(const Params& params, const LaneCurves& curves, int lane, double ppq, double envValue = 0.0,
                         double notePpq = 0.0, double freeSec = 0.0, double noteSec = 0.0) noexcept {
    return laneOutput(extractLaneConfigs(params), curves, lane, {ppq, notePpq, freeSec, noteSec}, envValue);
}

inline double laneSend(const Params& params, const LaneCurves& curves, int lane, double ppq, double envValue = 0.0,
                       double notePpq = 0.0, double freeSec = 0.0, double noteSec = 0.0) noexcept {
    return laneSend(extractLaneConfigs(params), curves, lane, {ppq, notePpq, freeSec, noteSec}, envValue,
                    static_cast<double>(params[ParamId::motion]));
}

inline LaneTarget laneTargetOf(const Params& params, int lane) noexcept {
    return static_cast<LaneTarget>(std::clamp(params.choice(laneParam(lane, LaneField::target)), 0, kLaneTargetCount - 1));
}

inline std::array<LaneTarget, kLaneCount> laneTargets(const Params& params) noexcept {
    std::array<LaneTarget, kLaneCount> targets{};
    for (int lane = 0; lane < kLaneCount; ++lane)
        targets[static_cast<std::size_t>(lane)] = laneTargetOf(params, lane);
    return targets;
}

// How far a full-depth lane moves each target in the target's own units.
inline constexpr std::array<float, kLaneTargetCount> kLaneSpans{{
    0.5f,   // morphX
    0.5f,   // morphY
    0.5f,   // morphZ
    24.0f,  // freq: ±2 octaves
    0.5f,   // res
    1.0f,   // transform
    0.5f,   // drive
    0.5f,   // spread
    0.5f,   // mix
    180.0f, // fit: degrees, wraps
    0.65f,  // fm: audio-rate FM depth
}};

inline float laneSum(const Params& params, const std::array<float, kLaneCount>& sends, LaneTarget target) noexcept {
    float sum = 0.0f;
    for (int lane = 0; lane < kLaneCount; ++lane)
        if (laneTargetOf(params, lane) == target) sum += sends[static_cast<std::size_t>(lane)];
    return sum;
}

// Every target's summed lane sends in one pass (same lane order, so identical to laneSum per target).
inline std::array<float, kLaneTargetCount>
laneSums(const std::array<LaneTarget, kLaneCount>& targets,
         const std::array<float, kLaneCount>& sends) noexcept HBA_NONBLOCKING {
    std::array<float, kLaneTargetCount> sums{};
    for (std::size_t lane = 0; lane < kLaneCount; ++lane)
        sums[static_cast<std::size_t>(targets[lane])] += sends[lane];
    return sums;
}

inline float laneApply(LaneTarget target, float base, float sum) noexcept {
    return base + kLaneSpans[static_cast<std::size_t>(target)] * sum;
}

}
