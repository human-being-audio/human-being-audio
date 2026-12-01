// SPDX-License-Identifier: GPL-3.0-or-later
// Canonical modulation lane routing, clock domains (Sync, Retrig, 1-Shot, Free Hz,
// Free Retrig), and deterministic waveforms shared across studio engines.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace hba::dsp {

inline constexpr int kLaneStepsPerCycle = 8;

inline constexpr std::array<std::string_view, 12> kLaneRateLabels{
    "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32",
};
inline constexpr std::array<double, 12> kLaneRateQuarters{
    32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125,
};
// The same rates with 16 and 32 bars in front, for a product whose lanes may move that slowly.
inline constexpr std::array<std::string_view, 14> kLaneLongRateLabels{
    "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2",
    "1/4",     "1/4T",    "1/8",    "1/8T",   "1/16",   "1/16T", "1/32",
};
inline constexpr std::array<double, 14> kLaneLongRateQuarters{
    128.0, 64.0, 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125,
};
inline constexpr std::array<std::string_view, 5> kLaneFollowLabels{"Own", "Lane 1", "Lane 2", "Lane 3", "Lane 4"};
inline constexpr std::array<std::string_view, 7> kLaneRatioLabels{
    "\u00f74", "\u00f73", "\u00f72", "\u00d71", "\u00d72", "\u00d73", "\u00d74",
};
inline constexpr std::array<double, 7> kLaneRatios{0.25, 1.0 / 3.0, 0.5, 1.0, 2.0, 3.0, 4.0};
inline constexpr std::array<std::string_view, 5> kLaneModeLabels{"Sync", "Retrig", "1-Shot", "Free", "Free R"};

inline constexpr float kLaneMinHz = 0.05f;
inline constexpr float kLaneMaxHz = 20.0f;
inline constexpr float kLaneDefaultHz = 0.5f;
// The slowest Free rate any product may offer; kLaneMinHz is the usual floor.
inline constexpr float kLaneFloorHz = 0.01f;

enum class LaneWaveform : std::uint8_t {
    sine = 0,
    triangle = 1,
    rampUp = 2,
    rampDown = 3,
    square = 4,
    steps = 5,
    custom = 6,
    // A smooth random walk: a new random level every cycle, eased into from the last.
    drift = 7,
    // A rise, a fall to a plateau, the plateau, and a release to zero: an ADSR drawn as one cycle.
    adsr = 8,
};

enum class LaneMode : std::uint8_t {
    sync = 0,
    retrig = 1,
    oneShot = 2,
    freeRun = 3,
    freeRetrig = 4,
};

// Time bases a lane can run on. hostPpq is the host position and notePpq the time since the current note
// began, both in quarter notes; noteSec is that note time in seconds and freeSec a free-running clock in
// seconds. releasePpq is the note time at which the note was released (negative while it is held), for
// 1-Shot lanes with a sustain point; seed varies Drift from note to note in the modes that restart on notes.
struct LaneClock {
    double hostPpq = 0.0;
    double notePpq = 0.0;
    double freeSec = 0.0;
    double noteSec = 0.0;
    double releasePpq = -1.0;
    std::uint32_t seed = 0;
};

// rateIndex indexes `rates` (kLaneRateQuarters, or kLaneLongRateQuarters for a product that offers them),
// phaseDeg is a phase offset in degrees, shape is a LaneWaveform as an int, and hz is the free-running rate
// (kLaneFloorHz..kLaneMaxHz) used by the Free and Free R modes. sustain and loop make the 1-Shot mode an
// envelope: below 1 the cycle stops at `sustain` (a position in it) while the note is held, or with `loop`
// runs from its start to `sustain` and round again, and from the release plays on from `sustain` to its end.
// At 1 a release changes nothing: the cycle plays once and holds its end, as 1-Shot always has.
struct LaneConfig {
    bool on = false;
    int rateIndex = 0;
    double phaseDeg = 0.0;
    double depth = 0.0;
    int shape = 0;
    int follow = 0;     // 0 = Own, 1..N = follow lane (follow - 1)
    int ratioIndex = 3; // index into kLaneRatios (3 = x1)
    LaneMode mode = LaneMode::sync;
    double hz = static_cast<double>(kLaneDefaultHz);
    double sustain = 1.0;
    bool loop = false;
    std::span<const double> rates = kLaneRateQuarters;
};

// Integer hash (Chris Wellons' lowbias32): fixed, so deterministic patterns never drift.
constexpr std::uint32_t laneHash(std::uint32_t x) noexcept HBA_NONBLOCKING {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

// The value of step `step` (0..kLaneStepsPerCycle-1) of `lane`, in -1..1.
constexpr double laneStepValue(int lane, int step) noexcept HBA_NONBLOCKING {
    const std::uint32_t h =
        laneHash(static_cast<std::uint32_t>(lane) * 0x9e3779b9U + static_cast<std::uint32_t>(step) + 1U);
    return static_cast<double>(h) / 2147483647.5 - 1.0;
}

// Lane phase in [0, 1) for a host position in quarter notes.
inline double lanePhase(double ppq, double lengthInQuarters, double phaseDegrees) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(ppq) || !std::isfinite(lengthInQuarters) || !(lengthInQuarters > 0.0) ||
        !std::isfinite(phaseDegrees))
        return 0.0;
    const double position = ppq / lengthInQuarters + phaseDegrees / 360.0;
    return position - std::floor(position);
}

// Free-running lane phase in [0, 1) for elapsed time in seconds at `hz` cycles/sec.
inline double lanePhaseHz(double seconds, double hz, double phaseDegrees) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(seconds) || !std::isfinite(hz) || !std::isfinite(phaseDegrees))
        return 0.0;
    const double position = seconds * std::max(0.0, hz) + phaseDegrees / 360.0;
    return position - std::floor(position);
}

// Built-in waveform value in [-1, 1] at `phase` in [0, 1).
inline double laneWaveform(LaneWaveform shape, double phase, int lane) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(phase))
        return 0.0;
    const double p = phase - std::floor(phase);
    switch (shape) {
    case LaneWaveform::sine:
        return std::sin(kTwoPi * p);
    case LaneWaveform::triangle:
        if (p < 0.25)
            return 4.0 * p;
        if (p < 0.75)
            return 2.0 - 4.0 * p;
        return 4.0 * p - 4.0;
    case LaneWaveform::rampUp:
        return 2.0 * p - 1.0;
    case LaneWaveform::rampDown:
        return 1.0 - 2.0 * p;
    case LaneWaveform::square:
        return p < 0.5 ? 1.0 : -1.0;
    case LaneWaveform::steps: {
        const int step = std::clamp(static_cast<int>(p * kLaneStepsPerCycle), 0, kLaneStepsPerCycle - 1);
        return laneStepValue(lane, step);
    }
    case LaneWaveform::adsr:
        if (p < 0.1)
            return 10.0 * p;
        if (p < 0.3)
            return 1.0 - 2.0 * (p - 0.1);
        if (p < 0.7)
            return 0.6;
        return 2.0 * (1.0 - p);
    case LaneWaveform::custom:
    case LaneWaveform::drift:
        break;
    }
    return 0.0;
}

// Drift at `position` (cycles, unwrapped): a random level in -1..1 at each whole cycle, eased from one to the
// next with a smoothstep, so it never steps and never leaves the range. The same lane and seed walk the same.
inline double laneDrift(double position, int lane, std::uint32_t seed) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(position))
        return 0.0;
    const double whole = std::floor(position);
    const double t = position - whole;
    const std::uint32_t base = laneHash(seed ^ (static_cast<std::uint32_t>(lane) * 0x85ebca6bU));
    const auto level = [base](double cycle) noexcept HBA_NONBLOCKING {
        const auto k = static_cast<std::uint32_t>(static_cast<std::int64_t>(cycle));
        return static_cast<double>(laneHash(base + k)) / 2147483647.5 - 1.0;
    };
    const double a = level(whole);
    return a + (level(whole + 1.0) - a) * (t * t * (3.0 - 2.0 * t));
}

constexpr bool laneModeIsFree(LaneMode mode) noexcept HBA_NONBLOCKING {
    return mode == LaneMode::freeRun || mode == LaneMode::freeRetrig;
}

// Cycle-safe follow-chain resolution: returns `lane` itself or the ultimate leader it follows.
template <std::size_t N>
inline int resolveLaneSource(const std::array<LaneConfig, N>& lanes, int lane) noexcept HBA_NONBLOCKING {
    if constexpr (N == 0)
        return 0;
    if (lane < 0 || lane >= static_cast<int>(N))
        return 0;
    int source = lane;
    for (std::size_t hop = 0; hop < N; ++hop) {
        const int follow = lanes[static_cast<std::size_t>(source)].follow - 1;
        if (follow < 0 || follow >= static_cast<int>(N) || follow == source)
            return source;
        source = follow;
    }
    return lane;
}

// True for modes whose phase restarts on each note (Retrig, 1-Shot, Free R).
constexpr bool laneModeRetriggers(LaneMode mode) noexcept HBA_NONBLOCKING {
    return mode == LaneMode::retrig || mode == LaneMode::oneShot || mode == LaneMode::freeRetrig;
}

// `mode` carried into the free-running (Hz) or tempo-synced (PPQ) clock domain, keeping whether it
// restarts on notes. 1-Shot has no free-running form and becomes Free R.
constexpr LaneMode laneModeInDomain(LaneMode mode, bool free) noexcept HBA_NONBLOCKING {
    if (free)
        return laneModeRetriggers(mode) ? LaneMode::freeRetrig : LaneMode::freeRun;
    if (mode == LaneMode::freeRun)
        return LaneMode::sync;
    if (mode == LaneMode::freeRetrig)
        return LaneMode::retrig;
    return mode;
}

// Effective timing mode for `lane`. A follower always runs in its leader's clock domain (Free / Free R
// Hz vs tempo-synced PPQ), so linked lanes stay ratio-accurate across BPMs instead of reading a
// tempo-synced leader's hidden Hz rate. Within that domain the rule is the same either way: if the
// leader restarts on notes (Retrig, 1-Shot, Free R) the follower takes the leader's mode so the pair
// stays phase-locked; otherwise the follower keeps its own mode, carried into the leader's domain.
template <std::size_t N>
inline LaneMode resolveLaneMode(const std::array<LaneConfig, N>& lanes, int lane) noexcept HBA_NONBLOCKING {
    if constexpr (N == 0)
        return LaneMode::sync;
    if (lane < 0 || lane >= static_cast<int>(N))
        return LaneMode::sync;
    const int source = resolveLaneSource(lanes, lane);
    const LaneMode own = lanes[static_cast<std::size_t>(lane)].mode;
    if (source == lane)
        return own;
    const LaneMode leader = lanes[static_cast<std::size_t>(source)].mode;
    if (laneModeRetriggers(leader))
        return leader;
    return laneModeInDomain(own, laneModeIsFree(leader));
}

template <std::size_t N>
inline bool resolveLaneUsesFreeClock(const std::array<LaneConfig, N>& lanes, int lane) noexcept HBA_NONBLOCKING {
    return laneModeIsFree(resolveLaneMode(lanes, lane));
}

// Cycle length in quarter notes for tempo-synced modes (leader rate divided by follower ratio).
template <std::size_t N>
inline double resolveLaneLengthQuarters(const std::array<LaneConfig, N>& lanes, int lane) noexcept HBA_NONBLOCKING {
    if constexpr (N == 0)
        return kLaneRateQuarters[0];
    if (lane < 0 || lane >= static_cast<int>(N))
        return kLaneRateQuarters[0];
    const int source = resolveLaneSource(lanes, lane);
    const auto& leader = lanes[static_cast<std::size_t>(source)];
    const std::span<const double> rates =
        leader.rates.empty() ? std::span<const double>(kLaneRateQuarters) : leader.rates;
    const auto rate = static_cast<std::size_t>(std::clamp(leader.rateIndex, 0, static_cast<int>(rates.size()) - 1));
    if (source == lane)
        return rates[rate];
    const auto ratio = static_cast<std::size_t>(
        std::clamp(lanes[static_cast<std::size_t>(lane)].ratioIndex, 0, static_cast<int>(kLaneRatios.size()) - 1));
    return rates[rate] / kLaneRatios[ratio];
}

// Cycle frequency in Hz for free-running modes (leader Hz multiplied by follower ratio).
template <std::size_t N>
inline double resolveLaneRateHz(const std::array<LaneConfig, N>& lanes, int lane) noexcept HBA_NONBLOCKING {
    if constexpr (N == 0)
        return static_cast<double>(kLaneDefaultHz);
    if (lane < 0 || lane >= static_cast<int>(N))
        return static_cast<double>(kLaneDefaultHz);
    const int source = resolveLaneSource(lanes, lane);
    const double rawHz = lanes[static_cast<std::size_t>(source)].hz;
    const double baseHz = std::isfinite(rawHz)
                              ? std::clamp(rawHz, static_cast<double>(kLaneFloorHz), static_cast<double>(kLaneMaxHz))
                              : static_cast<double>(kLaneDefaultHz);
    if (source == lane)
        return baseHz;
    const auto ratio = static_cast<std::size_t>(
        std::clamp(lanes[static_cast<std::size_t>(lane)].ratioIndex, 0, static_cast<int>(kLaneRatios.size()) - 1));
    return baseHz * kLaneRatios[ratio];
}

// The 1-Shot phase in [0, 1) for a cycle of `length` quarters, with the lane's sustain point and loop (see
// LaneConfig).
inline double laneOneShotPhase(const LaneConfig& cfg, double length, const LaneClock& clock) noexcept HBA_NONBLOCKING {
    constexpr double kEnd = 1.0 - 1.0e-6;
    const double offset = std::isfinite(cfg.phaseDeg) ? std::clamp(cfg.phaseDeg / 360.0, 0.0, 0.999999) : 0.0;
    const double len = std::max(length, 1.0e-6);
    const double notePpq = std::isfinite(clock.notePpq) ? std::max(0.0, clock.notePpq) : 0.0;
    const double sustain = std::isfinite(cfg.sustain) ? std::clamp(cfg.sustain, 0.0, 1.0) : 1.0;
    if (!(sustain < 1.0))
        return std::clamp(offset + notePpq / len, 0.0, kEnd);
    if (clock.releasePpq >= 0.0 && notePpq >= clock.releasePpq)
        return std::min(sustain + (notePpq - clock.releasePpq) / len, kEnd);
    const double progress = offset + notePpq / len;
    if (progress < sustain)
        return progress;
    return cfg.loop && sustain > 1.0e-6 ? std::fmod(progress, sustain) : sustain;
}

// Resolved phase in [0, 1) across all 5 studio lane modes.
template <std::size_t N>
inline double resolveLanePhase(const std::array<LaneConfig, N>& lanes, int lane,
                               const LaneClock& clock) noexcept HBA_NONBLOCKING {
    if constexpr (N == 0)
        return 0.0;
    if (lane < 0 || lane >= static_cast<int>(N))
        return 0.0;
    const double phaseDeg = lanes[static_cast<std::size_t>(lane)].phaseDeg;
    const LaneMode mode = resolveLaneMode(lanes, lane);
    if (laneModeIsFree(mode)) {
        const double clockSec = (mode == LaneMode::freeRetrig) ? std::max(0.0, clock.noteSec) : clock.freeSec;
        return lanePhaseHz(clockSec, resolveLaneRateHz(lanes, lane), phaseDeg);
    }
    const double length = resolveLaneLengthQuarters(lanes, lane);
    if (mode == LaneMode::oneShot)
        return laneOneShotPhase(lanes[static_cast<std::size_t>(lane)], length, clock);
    const double clockPpq = (mode == LaneMode::retrig) ? std::max(0.0, clock.notePpq) : clock.hostPpq;
    return lanePhase(clockPpq, length, phaseDeg);
}

// The same position counted in whole cycles too (unwrapped; 1-Shot stays in [0, 1)), for Drift, whose level
// changes every cycle.
template <std::size_t N>
inline double resolveLanePosition(const std::array<LaneConfig, N>& lanes, int lane,
                                  const LaneClock& clock) noexcept HBA_NONBLOCKING {
    const double phase = resolveLanePhase(lanes, lane, clock);
    if constexpr (N == 0)
        return phase;
    if (lane < 0 || lane >= static_cast<int>(N))
        return phase;
    const LaneMode mode = resolveLaneMode(lanes, lane);
    if (mode == LaneMode::oneShot)
        return phase;
    const double offset = lanes[static_cast<std::size_t>(lane)].phaseDeg / 360.0;
    double cycles = 0.0;
    if (laneModeIsFree(mode)) {
        const double clockSec = mode == LaneMode::freeRetrig ? std::max(0.0, clock.noteSec) : clock.freeSec;
        cycles = clockSec * resolveLaneRateHz(lanes, lane) + offset;
    } else {
        const double clockPpq = mode == LaneMode::retrig ? std::max(0.0, clock.notePpq) : clock.hostPpq;
        cycles = clockPpq / resolveLaneLengthQuarters(lanes, lane) + offset;
    }
    // The phase is exact; the whole part only has to count.
    return std::isfinite(cycles) ? std::floor(cycles - phase + 0.5) + phase : phase;
}

// Built-in or drawn-curve waveform value in [-1, 1] at `clock`.
template <std::size_t N>
inline double evaluateLaneOutput(const std::array<LaneConfig, N>& lanes, const std::array<Curve, N>& curves, int lane,
                                 const LaneClock& clock) noexcept HBA_NONBLOCKING {
    if constexpr (N == 0)
        return 0.0;
    if (lane < 0 || lane >= static_cast<int>(N))
        return 0.0;
    const int source = resolveLaneSource(lanes, lane);
    const auto shape = static_cast<LaneWaveform>(
        std::clamp(lanes[static_cast<std::size_t>(source)].shape, 0, static_cast<int>(LaneWaveform::adsr)));
    if (shape == LaneWaveform::drift) {
        const bool perNote = laneModeRetriggers(resolveLaneMode(lanes, lane));
        return laneDrift(resolveLanePosition(lanes, lane, clock), source, perNote ? clock.seed : 0U);
    }
    const double phase = resolveLanePhase(lanes, lane, clock);
    if (shape == LaneWaveform::custom)
        return evaluate(curves[static_cast<std::size_t>(source)], phase);
    return laneWaveform(shape, phase, source);
}

// Lane send in [-1, 1] (scaled by depth and global motion, or 0 when lane is off).
template <std::size_t N>
inline double evaluateLaneSend(const std::array<LaneConfig, N>& lanes, const std::array<Curve, N>& curves, int lane,
                               const LaneClock& clock, double motion) noexcept HBA_NONBLOCKING {
    if constexpr (N == 0)
        return 0.0;
    if (lane < 0 || lane >= static_cast<int>(N))
        return 0.0;
    const auto& cfg = lanes[static_cast<std::size_t>(lane)];
    if (!cfg.on)
        return 0.0;
    return evaluateLaneOutput(lanes, curves, lane, clock) * cfg.depth * motion;
}

} // namespace hba::dsp
