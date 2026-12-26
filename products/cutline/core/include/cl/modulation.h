// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Cutline's modulation: its sources (kModSources), the destinations its parameter table gives (hba/core/modulation.h
// derives them), the matrix, the Motion modulators' time and shape, and the macros' names.
//
// A voice reads its destinations when it is struck, so velocity and random move each hit on its own. Every other
// destination is read once per block, at its start: the engine resolves its bars with the Density, Dynamics and
// Velocity the routes play, and the grid resolves with the same values, which the engine reports.
#pragma once

#include "cl/params.h"

#include <hba/core/matrix.h>
#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace cl {

enum class ModSource : std::uint8_t {
    off,
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,
    motion1, // what Motion 1 sends: its shape now, times its depth (-1..1)
    motion2,
    velocity,  // the hit's velocity (0..1): read by a lane's voice when it is struck; 0 for everything else
    modWheel,  // the mod wheel played in (CC1, 0..1)
    pitchBend, // the pitch bend played in (-1..1)
    random,    // a new value at every hit (-1..1), each lane its own: read by the voices, 0 for everything else
    count
};
inline constexpr int kModSourceCount = static_cast<int>(ModSource::count);

constexpr ModSource macroSource(int macro) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + macro);
}
constexpr ModSource motionSource(int motion) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::motion1) + motion);
}

struct ModSourceInfo {
    std::string_view name; // menus and presets: "Macro 3", "Motion 1"
    std::string_view tag;  // on the source strip and after a control's label: "M3", "MO1"
    bool bipolar = false;  // -1..1; otherwise 0..1
};
inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},
    {"Macro 1", "M1", false},
    {"Macro 2", "M2", false},
    {"Macro 3", "M3", false},
    {"Macro 4", "M4", false},
    {"Macro 5", "M5", false},
    {"Macro 6", "M6", false},
    {"Macro 7", "M7", false},
    {"Macro 8", "M8", false},
    {"Motion 1", "MO1", true},
    {"Motion 2", "MO2", true},
    {"Velocity", "VEL", false},
    {"Mod wheel", "MW", false},
    {"Pitch bend", "PB", true},
    {"Random", "RND", true},
}};
constexpr const ModSourceInfo& modSourceInfo(ModSource source) noexcept {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1)];
}
std::optional<ModSource> findModSource(std::string_view name);

// Thirty-two slots: a factory preset's macros route here, with room left for the player.
inline constexpr int kModSlotCount = 32;

// The matrix (hba/core/matrix.h): the destinations are every continuous parameter that routes can reach, in table
// order. (`Matrix` is the plug-in's route store, so this one is ModMatrix.)
using ModMatrix = hba::core::ModMatrix<ParamId, ModSource, kParams, kModSources, kModSlotCount>;
using ModDest = ModMatrix::Dest;
using ModDestInfo = ModMatrix::DestInfo;
inline constexpr int kModDestCount = ModMatrix::kDestCount;
inline constexpr auto& kModDests = ModMatrix::kDests;
inline constexpr auto& kModDestIndex = ModMatrix::kDestIndex;

constexpr const ModDestInfo& modDestInfo(ModDest dest) noexcept { return ModMatrix::destInfo(dest); }
constexpr std::optional<ModDest> modDestFor(ParamId id) noexcept { return ModMatrix::destFor(id); }
constexpr ModDest destOf(ParamId id) noexcept { return *modDestFor(id); }
constexpr bool isDestination(ParamId id) noexcept { return modDestFor(id).has_value(); }
constexpr std::string_view destGroupName(ParamId id) noexcept {
    return kParamGroupNames[static_cast<std::size_t>(spec(id).group)];
}

static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::padX) && !modDestFor(ParamId::fillEvery) &&
              !modDestFor(ParamId::auditionGain) && !modDestFor(ParamId::motion1Shape));
static_assert(modDestInfo(destOf(ParamId::density)).scale == hba::core::ModScale::linear &&
              modDestInfo(destOf(ParamId::density)).reach == 1.0);
static_assert(modDestInfo(destOf(ParamId::motion1Speed)).scale == hba::core::ModScale::octaves &&
              modDestInfo(destOf(ParamId::motion2Phase)).scale == hba::core::ModScale::wrap);

using ModRoute = ModMatrix::Route;
using ModRoutes = ModMatrix::Routes;

// The macros' names, the user's or the preset's. An empty one names itself after what it moves.
using MacroNames = std::array<std::string, kMacroCount>;

// The current value of every source, -1..1 or 0..1 (see ModSourceInfo).
using ModSourceValues = ModMatrix::SourceValues;
using RouteSends = ModMatrix::Sends;

// `base` with every route applied: each destination moved by the sum of its routes' sends, in its own scale
// (hba::core::applyModulation), clamped to its range. A destination no route moves keeps its value exactly.
// `sends`, when given, receives each slot's send (its source through its map, times its amount).
inline void applyRoutes(const Params& base, const ModRoutes& routes, const ModSourceValues& sources, Params& out,
                        RouteSends* sends = nullptr) noexcept HBA_NONBLOCKING {
    out = base;
    std::array<double, kModDestCount> sums{};
    std::array<bool, kModDestCount> moved{};
    for (std::size_t slot = 0; slot < routes.size(); ++slot) {
        const ModRoute& r = routes[slot];
        const double send = hba::core::routeSend(r, sources, kModSources);
        if (sends != nullptr)
            (*sends)[slot] = static_cast<float>(send);
        if (!r.active())
            continue;
        const auto d = static_cast<std::size_t>(r.dest);
        if (d >= sums.size())
            continue;
        sums[d] += send;
        moved[d] = true;
    }
    for (std::size_t d = 0; d < sums.size(); ++d) {
        if (!moved[d])
            continue;
        const ModDestInfo& info = kModDests[d];
        out[info.param] = static_cast<float>(hba::core::displayValue(
            info, hba::core::applyModulation(info, static_cast<double>(base[info.param]), sums[d])));
    }
}

// Each Motion modulator is a tempo-locked cycle on the host's bars (the shared lane timing: a length in note values, a
// feel, a speed in musical steps, swing and phase), playing one of the shared shapes or its drawn curve. What it sends
// (its shape times its depth) is a matrix source, and it can also go straight out as a MIDI CC, channel pressure or
// pitch bend (MotionSend).
using MotionCurves = std::array<hba::dsp::Curve, kMotionCount>;
MotionCurves defaultMotionCurves();

inline hba::dsp::LaneTime motionTime(const Params& p, int motion) noexcept HBA_NONBLOCKING {
    std::array<hba::dsp::LaneConfig, 1> lane{};
    auto& c = lane[0];
    c.on = true;
    c.mode = hba::dsp::LaneMode::sync;
    c.rates = hba::dsp::kLaneLengthQuarters;
    c.rateIndex = std::clamp(p.choice(motionParam(motion, MotionField::length)), 0,
                             static_cast<int>(hba::dsp::kLaneLengthQuarters.size()) - 1);
    c.feel = std::clamp(p.choice(motionParam(motion, MotionField::feel)), 0, 2);
    c.speed = static_cast<double>(p[motionParam(motion, MotionField::speed)]);
    c.swing = std::clamp(static_cast<double>(p[motionParam(motion, MotionField::swing)]),
                         static_cast<double>(hba::dsp::kLaneSwingMin), static_cast<double>(hba::dsp::kLaneSwingMax));
    c.phaseDeg = static_cast<double>(p[motionParam(motion, MotionField::phase)]);
    c.shape = p.choice(motionParam(motion, MotionField::shape));
    return hba::dsp::resolveLaneTime(lane, 0);
}

inline hba::dsp::LaneWaveform motionShape(const Params& p, int motion) noexcept HBA_NONBLOCKING {
    return static_cast<hba::dsp::LaneWaveform>(std::clamp(p.choice(motionParam(motion, MotionField::shape)), 0,
                                                          static_cast<int>(hba::dsp::LaneWaveform::custom)));
}

// The shape's value at `phase` (0..1), -1..1, before depth.
inline double motionShapeValue(const Params& p, const MotionCurves& curves, int motion,
                               double phase) noexcept HBA_NONBLOCKING {
    return hba::dsp::laneShapeValue(motionShape(p, motion), curves[static_cast<std::size_t>(motion)], phase, motion);
}

// The phase a modulator plays at the host's position `ppq` (quarter notes).
inline double motionPhase(const hba::dsp::LaneTime& time, double ppq) noexcept HBA_NONBLOCKING {
    hba::dsp::LaneClock clock;
    clock.hostPpq = ppq;
    return hba::dsp::laneTimePhase(time, clock);
}

// What a modulator sends at `ppq`: its shape there, times its depth (-1..1).
inline double motionSend(const Params& p, const MotionCurves& curves, int motion, double ppq) noexcept HBA_NONBLOCKING {
    const double phase = motionPhase(motionTime(p, motion), ppq);
    return std::clamp(motionShapeValue(p, curves, motion, phase) *
                          static_cast<double>(p[motionParam(motion, MotionField::depth)]),
                      -1.0, 1.0);
}

inline MotionSend motionSendOf(const Params& p, int motion) noexcept HBA_NONBLOCKING {
    return static_cast<MotionSend>(
        std::clamp(p.choice(motionParam(motion, MotionField::send)), 0, kMotionSendCount - 1));
}

// The sum of what the modulators sending to `target` send, -1..1.
inline double motionSum(const Params& p, const std::array<double, kMotionCount>& sends,
                        MotionSend target) noexcept HBA_NONBLOCKING {
    double sum = 0.0;
    for (int m = 0; m < kMotionCount; ++m)
        if (motionSendOf(p, m) == target)
            sum += sends[static_cast<std::size_t>(m)];
    return std::clamp(sum, -1.0, 1.0);
}

// Everything a block plays with: the parameters as the routes move them, every source and every route's send. The
// modulators are read at the block's start; a route from one modulator to another's speed, phase, swing or depth
// takes effect a block later (the modulators read each other as they were at the end of the previous block).
struct ModReading {
    Params played{};
    ModSourceValues sources{};
    RouteSends sends{};
    std::array<hba::dsp::LaneTime, kMotionCount> time{};
    std::array<double, kMotionCount> depth{};  // each modulator's depth as played
    std::array<double, kMotionCount> motion{}; // what each sends at the block's start
};

struct MotionPlayback {
    std::array<hba::dsp::LaneTransition, kMotionCount> transitions{};
    double seconds = 0.0;
    double next = 0.0;

    void startBlock(double duration) noexcept HBA_NONBLOCKING {
        seconds = next;
        next += duration;
    }
};

// What modulator `motion` sends at `ppq` within the block `reading` was read for: its time and depth as the block
// plays them, its shape (a setting no route moves) from `params`.
inline double motionSendAt(const ModReading& reading, const Params& params, const MotionCurves& curves, int motion,
                           double ppq, MotionPlayback* playback = nullptr,
                           double offsetSeconds = 0.0) noexcept HBA_NONBLOCKING {
    const auto i = static_cast<std::size_t>(motion);
    const auto& time = reading.time[i];
    const double target = motionShapeValue(params, curves, motion, motionPhase(time, ppq));
    const double value =
        playback ? playback->transitions[i].play(time, playback->seconds + offsetSeconds, target) : target;
    return std::clamp(value * reading.depth[i], -1.0, 1.0);
}

// What a controller plays in: the mod wheel (0..1) and the pitch bend (-1..1).
struct PlayedControls {
    double modWheel = 0.0;
    double pitchBend = 0.0;

    bool operator==(const PlayedControls&) const = default;
};

inline void readModulation(const Params& params, const ModRoutes& routes, const MotionCurves& curves, double ppq,
                           const std::array<double, kMotionCount>& previousMotion, ModReading& out,
                           const PlayedControls& controls = {},
                           MotionPlayback* playback = nullptr) noexcept HBA_NONBLOCKING {
    for (auto& x : out.sources)
        x = 0.0;
    out.sources[static_cast<std::size_t>(ModSource::modWheel)] = std::clamp(controls.modWheel, 0.0, 1.0);
    out.sources[static_cast<std::size_t>(ModSource::pitchBend)] = std::clamp(controls.pitchBend, -1.0, 1.0);
    for (int k = 0; k < kMacroCount; ++k)
        out.sources[static_cast<std::size_t>(macroSource(k))] =
            std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
    for (int m = 0; m < kMotionCount; ++m)
        out.sources[static_cast<std::size_t>(motionSource(m))] = previousMotion[static_cast<std::size_t>(m)];
    // The modulators' own settings as the routes play them, then what they send now.
    Params first;
    applyRoutes(params, routes, out.sources, first);
    for (int m = 0; m < kMotionCount; ++m) {
        const auto i = static_cast<std::size_t>(m);
        out.time[i] = motionTime(first, m);
        out.depth[i] = static_cast<double>(first[motionParam(m, MotionField::depth)]);
        out.motion[i] = motionSendAt(out, first, curves, m, ppq, playback);
        out.sources[static_cast<std::size_t>(motionSource(m))] = out.motion[i];
    }
    applyRoutes(params, routes, out.sources, out.played, &out.sends);
}

// A lane's voice as one hit plays it: the values as set, moved by every route to that voice with the block's sources
// and the hit's own velocity (0..1) and random value (-1..1).
inline kit::Voice voiceAtHit(const Params& base, const ModRoutes& routes, ModSourceValues sources, int lane,
                             double velocity, double random) noexcept HBA_NONBLOCKING {
    sources[static_cast<std::size_t>(ModSource::velocity)] = std::clamp(velocity, 0.0, 1.0);
    sources[static_cast<std::size_t>(ModSource::random)] = std::clamp(random, -1.0, 1.0);
    std::array<double, kit::kFieldCount> sums{};
    bool any = false;
    for (const ModRoute& r : routes) {
        if (!r.active())
            continue;
        const auto d = static_cast<std::size_t>(r.dest);
        if (d >= kModDests.size())
            continue;
        const ParamId id = kModDests[d].param;
        if (voiceOf(id) != lane)
            continue;
        sums[static_cast<std::size_t>(fieldOf(id))] += hba::core::routeSend(r, sources, kModSources);
        any = true;
    }
    if (!any)
        return readVoice(base, lane);
    Params moved = base;
    for (int f = 0; f < kit::kFieldCount; ++f) {
        const double sum = sums[static_cast<std::size_t>(f)];
        if (sum == 0.0)
            continue;
        const ParamId id = voiceParam(lane, static_cast<kit::Field>(f));
        const ModDestInfo& info = modDestInfo(destOf(id));
        moved[id] = static_cast<float>(
            hba::core::displayValue(info, hba::core::applyModulation(info, static_cast<double>(base[id]), sum)));
    }
    return readVoice(moved, lane);
}

std::string_view sourceName(ModSource source);
std::string_view destKey(ModDest dest);
std::optional<ModDest> findDest(std::string_view key);

} // namespace cl
