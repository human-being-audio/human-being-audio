// SPDX-License-Identifier: GPL-3.0-or-later
// Canonical modulation lane routing, clock domains (Sync, Retrig, 1-Shot, Free Hz,
// Free Retrig), and deterministic waveforms shared across studio engines.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace hba::dsp {

inline constexpr int kLaneStepsPerCycle = 8;

inline constexpr std::array<std::string_view, 12> kLaneRateLabels{
    "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32",
};
inline constexpr std::array<double, 12> kLaneRateQuarters{
    32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125,
};
inline constexpr std::array<std::string_view, 7> kLaneRatioLabels{
    "\u00f74", "\u00f73", "\u00f72", "\u00d71", "\u00d72", "\u00d73", "\u00d74",
};
inline constexpr std::array<double, 7> kLaneRatios{0.25, 1.0 / 3.0, 0.5, 1.0, 2.0, 3.0, 4.0};

inline constexpr float kLaneMinHz = 0.05f;
inline constexpr float kLaneMaxHz = 20.0f;
inline constexpr float kLaneDefaultHz = 0.5f;
// The slowest Free rate any product may offer; kLaneMinHz is the usual floor.
inline constexpr float kLaneFloorHz = 0.01f;

// A lane's cycle in note values: a straight length, from 32 bars to a 32nd, and a feel that stretches it
// (dotted, x1.5) or squeezes it (triplet, x2/3). The editor draws the shape on the straight length's grid
// (bars, beats, sixteenths); the feel and the speed only change how fast it is read.
inline constexpr std::array<std::string_view, 11> kLaneLengthLabels{
    "32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32",
};
inline constexpr std::array<double, 11> kLaneLengthQuarters{
    128.0, 64.0, 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125,
};
enum class LaneFeel : std::uint8_t { straight = 0, dotted = 1, triplet = 2 };
inline constexpr std::array<std::string_view, 3> kLaneFeelLabels{"Straight", "Dotted", "Triplet"};
inline constexpr std::array<double, 3> kLaneFeelFactors{1.0, 1.5, 2.0 / 3.0};

constexpr double laneFeelFactor(int feel) noexcept HBA_NONBLOCKING {
    return kLaneFeelFactors[static_cast<std::size_t>(
        std::clamp(feel, 0, static_cast<int>(kLaneFeelFactors.size()) - 1))];
}

// Speed: a performance control that reads the cycle faster or slower in musical steps, so the shape stays
// on the grid whatever it is set to (or swept to). A value between two steps plays the nearer one, nearer
// meaning by ratio (in octaves), so x1.22 plays x1 and x1.23 plays x1.5.
inline constexpr std::array<double, 9> kLaneSpeeds{0.25, 1.0 / 3.0, 0.5, 2.0 / 3.0, 1.0, 1.5, 2.0, 3.0, 4.0};
inline constexpr std::array<std::string_view, 9> kLaneSpeedLabels{
    "÷4", "÷3", "÷2", "÷1.5", "×1", "×1.5", "×2", "×3", "×4",
};
inline constexpr float kLaneSpeedMin = 0.25f;
inline constexpr float kLaneSpeedMax = 4.0f;
inline constexpr int kLaneSpeedUnity = 4; // the index of x1

constexpr int laneSpeedIndex(double speed) noexcept HBA_NONBLOCKING {
    if (!(speed > 0.0) || !(speed < 1.0e9))
        return kLaneSpeedUnity;
    int best = kLaneSpeedUnity;
    double nearest = 1.0e300;
    for (std::size_t i = 0; i < kLaneSpeeds.size(); ++i) {
        // The ratio between the two, always >= 1: the step it is fewest octaves from.
        const double s = kLaneSpeeds[i];
        const double ratio = speed > s ? speed / s : s / speed;
        if (ratio < nearest) {
            nearest = ratio;
            best = static_cast<int>(i);
        }
    }
    return best;
}
// The speed a lane plays at for a set (or modulated) speed: always one of kLaneSpeeds, exactly.
constexpr double laneSpeedStep(double speed) noexcept HBA_NONBLOCKING {
    return kLaneSpeeds[static_cast<std::size_t>(laneSpeedIndex(speed))];
}

// Swing, in the host's time: in every pair of sixteenths the first takes `swing` of the pair. 0.5 is
// straight, 2/3 a triplet shuffle, 0.75 the most. A lane reads its shape at laneSwingWarp(clock): a step
// drawn on the second sixteenth of a pair starts late by the swing, and every eighth note stays put.
inline constexpr double kLaneSwingPairQuarters = 0.5;
inline constexpr float kLaneSwingMin = 0.5f;
inline constexpr float kLaneSwingMax = 0.75f;

inline double laneSwingWarp(double quarters, double swing) noexcept HBA_NONBLOCKING {
    // Straight leaves the clock exactly as it was, so a lane without swing plays bit for bit as before.
    if (!(swing > 0.5) || !std::isfinite(quarters))
        return quarters;
    const double w = std::min(swing, static_cast<double>(kLaneSwingMax));
    const double pairs = quarters / kLaneSwingPairQuarters;
    const double pair = std::floor(pairs);
    const double u = pairs - pair;
    const double straight = u < w ? 0.5 * u / w : 0.5 + 0.5 * (u - w) / (1.0 - w);
    return (pair + straight) * kLaneSwingPairQuarters;
}

// The inverse: when (in the host's time) the shape reaches a straight position. The editor places swung
// grid lines with it.
inline double laneSwingUnwarp(double straight, double swing) noexcept HBA_NONBLOCKING {
    if (!(swing > 0.5) || !std::isfinite(straight))
        return straight;
    const double w = std::min(swing, static_cast<double>(kLaneSwingMax));
    const double pairs = straight / kLaneSwingPairQuarters;
    const double pair = std::floor(pairs);
    const double u = pairs - pair;
    const double swung = u < 0.5 ? 2.0 * u * w : w + 2.0 * (u - 0.5) * (1.0 - w);
    return (pair + swung) * kLaneSwingPairQuarters;
}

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

struct FreeLaneOrigin {
    double seconds = 0.0;
    double cycles = 0.0;

    double position(double now, double hz) const noexcept HBA_NONBLOCKING { return cycles + (now - seconds) * hz; }
};

// rateIndex indexes `rates` (kLaneRateQuarters, or a product's own table of note lengths in quarters),
// phaseDeg is a phase offset in degrees, shape is a LaneWaveform as an int, and hz is the free-running rate
// (kLaneFloorHz..kLaneMaxHz) used by the Free and Free R modes. sustain and loop make the 1-Shot mode an
// envelope: below 1 the cycle stops at `sustain` (a position in it) while the note is held, or with `loop`
// runs from its start to `sustain` and round again, and from the release plays on from `sustain` to its end.
// At 1 a release changes nothing: the cycle plays once and holds its end.
// feel stretches a tempo cycle (LaneFeel), speed reads the cycle faster or slower in kLaneSpeeds' steps
// (in either clock domain) and swing delays every second sixteenth of the tempo clocks (Sync and Retrig).
// Left at their defaults they change nothing, bit for bit.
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
    int feel = 0;       // LaneFeel
    double speed = 1.0; // played at laneSpeedStep(speed)
    double swing = 0.5; // 0.5 (straight) .. kLaneSwingMax
    FreeLaneOrigin origin{};
};

// Every modulator's lane as a product's parameters set it, for the products whose modulators share one layout:
// `modParam(lane, Field::on)` names a lane's switch, and Field's rate, phase, depth, shape, mode, hz, sustain, loop,
// feel, speed and swing (plus follow and ratio where the product has them) the rest. `modParam` is the product's,
// found beside `Field` (argument-dependent lookup); `params` reads a switch with `on` or `flag`, a choice with
// `choice` and a value with `[]`. `rates` is the product's rate table. A shape, mode or feel out of range is held to
// the last one.
template <std::size_t Count, typename Field, typename Params>
inline std::array<LaneConfig, Count> laneConfigs(const Params& params,
                                                 std::span<const double> rates) noexcept HBA_NONBLOCKING {
    using ParamId = decltype(modParam(0, Field::on));
    const auto readFlag = [&](ParamId id) noexcept HBA_NONBLOCKING {
        if constexpr (requires { params.on(id); })
            return params.on(id);
        else
            return params.flag(id);
    };
    std::array<LaneConfig, Count> lanes{};
    for (std::size_t i = 0; i < Count; ++i) {
        const int lane = static_cast<int>(i);
        auto& cfg = lanes[i];
        cfg.on = readFlag(modParam(lane, Field::on));
        cfg.rateIndex = params.choice(modParam(lane, Field::rate));
        cfg.phaseDeg = static_cast<double>(params[modParam(lane, Field::phase)]);
        cfg.depth = static_cast<double>(params[modParam(lane, Field::depth)]);
        cfg.shape = std::clamp(params.choice(modParam(lane, Field::shape)), 0, static_cast<int>(LaneWaveform::adsr));
        if constexpr (requires { Field::follow; })
            cfg.follow = params.choice(modParam(lane, Field::follow));
        if constexpr (requires { Field::ratio; })
            cfg.ratioIndex = params.choice(modParam(lane, Field::ratio));
        cfg.mode = static_cast<LaneMode>(
            std::clamp(params.choice(modParam(lane, Field::mode)), 0, static_cast<int>(LaneMode::freeRetrig)));
        cfg.hz = static_cast<double>(params[modParam(lane, Field::hz)]);
        cfg.sustain = static_cast<double>(params[modParam(lane, Field::sustain)]);
        cfg.loop = readFlag(modParam(lane, Field::loop));
        cfg.rates = rates;
        cfg.feel =
            std::clamp(params.choice(modParam(lane, Field::feel)), 0, static_cast<int>(kLaneFeelFactors.size()) - 1);
        cfg.speed = static_cast<double>(params[modParam(lane, Field::speed)]);
        cfg.swing = static_cast<double>(params[modParam(lane, Field::swing)]);
    }
    return lanes;
}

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
inline double lanePhaseHz(double seconds, double hz, double phaseDegrees,
                          FreeLaneOrigin origin = {}) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(seconds) || !std::isfinite(hz) || !std::isfinite(phaseDegrees))
        return 0.0;
    const double position = origin.position(seconds, std::max(0.0, hz)) + phaseDegrees / 360.0;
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
    // The leader's cycle as it plays it: its length, stretched by its feel, read at its speed.
    const double led = rates[rate] * laneFeelFactor(leader.feel) / laneSpeedStep(leader.speed);
    if (source == lane)
        return led;
    const auto& own = lanes[static_cast<std::size_t>(lane)];
    const auto ratio =
        static_cast<std::size_t>(std::clamp(own.ratioIndex, 0, static_cast<int>(kLaneRatios.size()) - 1));
    return led / kLaneRatios[ratio] / laneSpeedStep(own.speed);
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
    const double baseHz =
        (std::isfinite(rawHz) ? std::clamp(rawHz, static_cast<double>(kLaneFloorHz), static_cast<double>(kLaneMaxHz))
                              : static_cast<double>(kLaneDefaultHz)) *
        laneSpeedStep(lanes[static_cast<std::size_t>(source)].speed);
    if (source == lane)
        return baseHz;
    const auto& own = lanes[static_cast<std::size_t>(lane)];
    const auto ratio =
        static_cast<std::size_t>(std::clamp(own.ratioIndex, 0, static_cast<int>(kLaneRatios.size()) - 1));
    return baseHz * kLaneRatios[ratio] * laneSpeedStep(own.speed);
}

// The 1-Shot phase in [0, 1) for a cycle of `length` quarters, with the lane's sustain point and loop (see
// LaneConfig).
inline double laneOneShotPhase(const LaneConfig& cfg, double length, const LaneClock& clock) noexcept HBA_NONBLOCKING {
    constexpr double kEnd = 1.0 - 1.0e-6;
    const double offset = std::isfinite(cfg.phaseDeg) ? std::min(frac(cfg.phaseDeg / 360.0), kEnd) : 0.0;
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
        return lanePhaseHz(clockSec, resolveLaneRateHz(lanes, lane), phaseDeg,
                           lanes[static_cast<std::size_t>(lane)].origin);
    }
    const double length = resolveLaneLengthQuarters(lanes, lane);
    if (mode == LaneMode::oneShot)
        return laneOneShotPhase(lanes[static_cast<std::size_t>(lane)], length, clock);
    const double clockPpq = (mode == LaneMode::retrig) ? std::max(0.0, clock.notePpq) : clock.hostPpq;
    return lanePhase(laneSwingWarp(clockPpq, lanes[static_cast<std::size_t>(lane)].swing), length, phaseDeg);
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
        cycles =
            lanes[static_cast<std::size_t>(lane)].origin.position(clockSec, resolveLaneRateHz(lanes, lane)) + offset;
    } else {
        const double clockPpq = mode == LaneMode::retrig ? std::max(0.0, clock.notePpq) : clock.hostPpq;
        cycles = laneSwingWarp(clockPpq, lanes[static_cast<std::size_t>(lane)].swing) /
                     resolveLaneLengthQuarters(lanes, lane) +
                 offset;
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

// Everything about when a lane plays, in one value: what an editor draws its grid, playhead and timeline
// from. laneTimePhase(resolveLaneTime(lanes, l), clock) is resolveLanePhase(lanes, l, clock), exactly.
struct LaneTime {
    LaneMode mode = LaneMode::sync;
    double quarters = 4.0;     // one cycle as played, in quarter notes (the tempo modes)
    double gridQuarters = 4.0; // the straight length the shape is drawn on (its bars, beats, sixteenths)
    double hz = static_cast<double>(kLaneDefaultHz); // cycles per second as played (the free modes)
    double speed = 1.0;                              // the step it plays at
    int feel = 0;                                    // LaneFeel
    double swing = 0.5;
    double phaseDeg = 0.0;
    double sustain = 1.0; // 1-Shot
    bool loop = false;
    FreeLaneOrigin origin{};

    bool tempo() const noexcept HBA_NONBLOCKING { return !laneModeIsFree(mode); }
    bool restarts() const noexcept HBA_NONBLOCKING { return laneModeRetriggers(mode); }
};

class LaneTransition {
  public:
    void reset() noexcept HBA_NONBLOCKING { lastSec_ = -1.0; }

    bool startsAt(double seconds) const noexcept HBA_NONBLOCKING { return lastSec_ < 0.0 || seconds < lastSec_; }

    double play(const LaneTime& time, double seconds, double target, bool retrigger = false) noexcept HBA_NONBLOCKING {
        const double elapsed = seconds - lastSec_;
        const bool restart = retrigger || startsAt(seconds);
        const bool gridChanged = time.tempo() && (time.quarters != quarters_ || time.swing != swing_);
        if (restart)
            remaining_ = 0.0;
        else if (time.mode != mode_ || time.phaseDeg != phase_ || gridChanged)
            remaining_ = kTransitionSeconds + elapsed;

        mode_ = time.mode;
        phase_ = time.phaseDeg;
        quarters_ = time.quarters;
        swing_ = time.swing;
        lastSec_ = seconds;
        if (!restart && remaining_ > elapsed) {
            mix_ = elapsed / remaining_;
            remaining_ -= elapsed;
        } else {
            mix_ = 1.0;
            remaining_ = 0.0;
        }
        value_ = blend(value_, target);
        return value_;
    }

    double blend(double previous, double target) const noexcept HBA_NONBLOCKING {
        return mix_ == 1.0 ? target : previous + (target - previous) * mix_;
    }

  private:
    static constexpr double kTransitionSeconds = 0.003;
    double lastSec_ = -1.0, quarters_ = 0.0, phase_ = 0.0, swing_ = 0.5;
    double value_ = 0.0, remaining_ = 0.0, mix_ = 1.0;
    LaneMode mode_ = LaneMode::sync;
};

class LanePlayback {
  public:
    template <std::size_t N>
    double play(std::array<LaneConfig, N>& lanes, const std::array<Curve, N>& curves, int lane,
                const LaneClock& clock) noexcept HBA_NONBLOCKING {
        if (lane < 0 || lane >= static_cast<int>(N))
            return 0.0;
        auto& cfg = lanes[static_cast<std::size_t>(lane)];
        LaneTime time;
        time.mode = resolveLaneMode(lanes, lane);
        time.phaseDeg = cfg.phaseDeg;
        time.swing = cfg.swing;
        const bool retrigger = time.restarts() && (clock.seed != seed_ || clock.noteSec < lastNoteSec_);
        if (time.tempo()) {
            time.quarters = resolveLaneLengthQuarters(lanes, lane);
            origin_ = {};
        } else {
            time.hz = resolveLaneRateHz(lanes, lane);
            if (transition_.startsAt(clock.freeSec) || retrigger || time.mode != mode_) {
                origin_ = {};
            } else if (time.hz != hz_) {
                const double now = time.restarts() ? clock.noteSec : clock.freeSec;
                origin_ = {now, origin_.position(now, hz_)};
            }
            hz_ = time.hz;
        }
        cfg.origin = origin_;
        lastNoteSec_ = clock.noteSec;
        seed_ = clock.seed;
        mode_ = time.mode;
        return transition_.play(time, clock.freeSec, evaluateLaneOutput(lanes, curves, lane, clock), retrigger);
    }

    template <std::size_t N>
    double send(std::array<LaneConfig, N>& lanes, const std::array<Curve, N>& curves, int lane, const LaneClock& clock,
                double motion) noexcept HBA_NONBLOCKING {
        if (lane < 0 || lane >= static_cast<int>(N))
            return 0.0;
        auto& cfg = lanes[static_cast<std::size_t>(lane)];
        if (!cfg.on) {
            transition_.reset();
            cfg.origin = {};
            return 0.0;
        }
        return play(lanes, curves, lane, clock) * cfg.depth * motion;
    }

  private:
    FreeLaneOrigin origin_{};
    LaneTransition transition_{};
    double lastNoteSec_ = 0.0, hz_ = 0.0;
    std::uint32_t seed_ = 0;
    LaneMode mode_ = LaneMode::sync;
};

template <std::size_t N>
inline LaneTime resolveLaneTime(const std::array<LaneConfig, N>& lanes, int lane) noexcept HBA_NONBLOCKING {
    LaneTime t;
    if constexpr (N == 0)
        return t;
    if (lane < 0 || lane >= static_cast<int>(N))
        return t;
    const auto& own = lanes[static_cast<std::size_t>(lane)];
    const int source = resolveLaneSource(lanes, lane);
    const auto& leader = lanes[static_cast<std::size_t>(source)];
    t.mode = resolveLaneMode(lanes, lane);
    t.quarters = resolveLaneLengthQuarters(lanes, lane);
    t.hz = resolveLaneRateHz(lanes, lane);
    const std::span<const double> rates =
        leader.rates.empty() ? std::span<const double>(kLaneRateQuarters) : leader.rates;
    const double straight =
        rates[static_cast<std::size_t>(std::clamp(leader.rateIndex, 0, static_cast<int>(rates.size()) - 1))];
    const auto ratio =
        static_cast<std::size_t>(std::clamp(own.ratioIndex, 0, static_cast<int>(kLaneRatios.size()) - 1));
    t.gridQuarters = source == lane ? straight : straight / kLaneRatios[ratio];
    t.speed = laneSpeedStep(own.speed);
    t.feel = std::clamp(leader.feel, 0, static_cast<int>(kLaneFeelFactors.size()) - 1);
    t.swing = own.swing;
    t.phaseDeg = own.phaseDeg;
    t.sustain = own.sustain;
    t.loop = own.loop;
    t.origin = own.origin;
    return t;
}

// The phase a lane with time `t` plays at `clock`: the same arithmetic as resolveLanePhase.
inline double laneTimePhase(const LaneTime& t, const LaneClock& clock) noexcept HBA_NONBLOCKING {
    if (laneModeIsFree(t.mode)) {
        const double clockSec = (t.mode == LaneMode::freeRetrig) ? std::max(0.0, clock.noteSec) : clock.freeSec;
        return lanePhaseHz(clockSec, t.hz, t.phaseDeg, t.origin);
    }
    if (t.mode == LaneMode::oneShot) {
        LaneConfig cfg;
        cfg.phaseDeg = t.phaseDeg;
        cfg.sustain = t.sustain;
        cfg.loop = t.loop;
        return laneOneShotPhase(cfg, t.quarters, clock);
    }
    const double clockPpq = (t.mode == LaneMode::retrig) ? std::max(0.0, clock.notePpq) : clock.hostPpq;
    return lanePhase(laneSwingWarp(clockPpq, t.swing), t.quarters, t.phaseDeg);
}

// A tempo lane's phase at a position on its own clock (quarter notes: the host's for Sync, the note's for
// Retrig), as an editor's timeline reads it.
inline double laneTimePhaseAt(const LaneTime& t, double quarters) noexcept HBA_NONBLOCKING {
    LaneClock clock;
    clock.hostPpq = quarters;
    clock.notePpq = quarters;
    return laneTimePhase(t, clock);
}

// The value of a lane waveform at `position` (cycles, unwrapped: Drift reads the whole cycles too), with
// `curve` for a custom one: the one formula every engine and editor reads.
inline double laneShapeValue(LaneWaveform shape, const Curve& curve, double position, int lane,
                             std::uint32_t seed = 0) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(position))
        return 0.0;
    if (shape == LaneWaveform::drift)
        return laneDrift(position, lane, seed);
    const double phase = position - std::floor(position);
    if (shape == LaneWaveform::custom)
        return static_cast<double>(evaluate(curve, phase));
    return laneWaveform(shape, phase, lane);
}

// "x1.5", "÷2": the step a speed plays at.
constexpr std::string_view laneSpeedLabel(double speed) noexcept HBA_NONBLOCKING {
    return kLaneSpeedLabels[static_cast<std::size_t>(laneSpeedIndex(speed))];
}

// A typed speed: "x2", "×2", "2", "*2", "÷2", "/2", "1/2", "0.5", "half", "double", "normal". Not for the
// audio thread.
inline std::optional<double> parseLaneSpeed(std::string_view text) {
    std::string t;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c == 0xc3 && i + 1 < text.size()) { // × (c3 97) and ÷ (c3 b7)
            const auto d = static_cast<unsigned char>(text[i + 1]);
            if (d == 0x97 || d == 0xb7) {
                t.push_back(d == 0x97 ? 'x' : '/');
                ++i;
                continue;
            }
        }
        if (c != ' ' && c != '\t')
            t.push_back(static_cast<char>(std::tolower(c)));
    }
    if (t.empty())
        return std::nullopt;
    if (t == "half")
        return 0.5;
    if (t == "double")
        return 2.0;
    if (t == "normal")
        return 1.0;
    bool divide = false;
    std::size_t at = 0;
    if (t[0] == 'x' || t[0] == '*') {
        at = 1;
    } else if (t[0] == '/') {
        divide = true;
        at = 1;
    }
    const std::string body = t.substr(at);
    double value = 0.0;
    const auto slash = body.find('/');
    char* end = nullptr;
    if (slash != std::string::npos) {
        const double num = std::strtod(body.c_str(), &end);
        if (end != body.c_str() + slash)
            return std::nullopt;
        const double den = std::strtod(body.c_str() + slash + 1, &end);
        if (end != body.c_str() + body.size() || !(den > 0.0))
            return std::nullopt;
        value = num / den;
    } else {
        value = std::strtod(body.c_str(), &end);
        if (body.empty() || end != body.c_str() + body.size())
            return std::nullopt;
    }
    if (!(value > 0.0) || !std::isfinite(value))
        return std::nullopt;
    return laneSpeedStep(divide ? 1.0 / value : value);
}

} // namespace hba::dsp
