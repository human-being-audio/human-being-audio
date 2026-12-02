// SPDX-License-Identifier: AGPL-3.0-or-later
// Strike Body's modulation: its sources, the destinations its parameter table gives (hba/core/modulation.h
// derives them), its sixteen-slot matrix, the drawn curves of its two envelopes and its LFO, and the
// macros' names. The engine plays these and the editor draws them, from this one definition.
#pragma once

#include "sb/params.h"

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

namespace sb {

enum class ModSource : std::uint8_t {
    off,
    env1,     // a drawn one-shot curve, restarted by every hit (0..1)
    env2,     // a second one
    lfo,      // the LFO: synced, retriggered by each hit, or free (-1..1)
    velocity, // the hit's velocity (0..1)
    note,     // the hit's MIDI note: 0 at C4 (60), -1 two octaves down, 1 two octaves up
    random,   // a new level for every hit (-1..1)
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,
    count
};
inline constexpr int kModSourceCount = static_cast<int>(ModSource::count);

constexpr ModSource macroSource(int macro) {
    return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + macro);
}

struct ModSourceInfo {
    std::string_view name; // menus and presets: "Env 1", "Macro 3"
    std::string_view tag;  // on the source strip and after a control's label: "E1", "M3"
    bool bipolar = false;  // -1..1; otherwise 0..1
};
inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},
    {"Env 1", "E1", false},
    {"Env 2", "E2", false},
    {"LFO", "LFO", true},
    {"Velocity", "Vel", false},
    {"Note", "Note", true},
    {"Random", "Rnd", true},
    {"Macro 1", "M1", false},
    {"Macro 2", "M2", false},
    {"Macro 3", "M3", false},
    {"Macro 4", "M4", false},
    {"Macro 5", "M5", false},
    {"Macro 6", "M6", false},
    {"Macro 7", "M7", false},
    {"Macro 8", "M8", false},
}};
constexpr const ModSourceInfo& modSourceInfo(ModSource source) {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1)];
}
std::optional<ModSource> findModSource(std::string_view name);

// Destinations: every continuous parameter that routes can reach, in table order.
enum class ModDest : std::uint8_t {};
inline constexpr int kModDestCount = hba::core::countModDests(kParams);
using ModDestInfo = hba::core::ModDestInfo<ParamId>;
inline constexpr auto kModDests = hba::core::makeModDests<kModDestCount, ParamId>(kParams);
inline constexpr auto kModDestIndex = hba::core::makeModDestIndex(kParams);
static_assert(kModDestCount < 256, "ModDest is a byte");

constexpr const ModDestInfo& modDestInfo(ModDest dest) {
    return kModDests[std::min(static_cast<std::size_t>(dest), kModDests.size() - 1)];
}
// The destination that moves a parameter, if routes can reach it.
constexpr std::optional<ModDest> modDestFor(ParamId id) {
    if (id >= ParamId::count)
        return std::nullopt;
    const int index = kModDestIndex[static_cast<std::size_t>(id)];
    if (index < 0)
        return std::nullopt;
    return static_cast<ModDest>(index);
}
constexpr ModDest destOf(ParamId id) { return *modDestFor(id); }
// The group a destination's parameter sits in, for grouped menus.
constexpr std::string_view destGroupName(ParamId id) {
    return kParamGroupNames[static_cast<std::size_t>(spec(id).group)];
}

static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::bodyWave) && !modDestFor(ParamId::env1Time) &&
              !modDestFor(ParamId::lfoHz) && !modDestFor(ParamId::quality));
static_assert(modDestInfo(destOf(ParamId::bodyHz)).scale == ModScale::octaves &&
              modDestInfo(destOf(ParamId::bodyHz)).reach == 2.0 &&
              modDestInfo(destOf(ParamId::bodyHz)).timing == ModTiming::sample);
static_assert(modDestInfo(destOf(ParamId::bodyPhase)).scale == ModScale::wrap &&
              modDestInfo(destOf(ParamId::bodyPhase)).timing == ModTiming::hit);
static_assert(modDestInfo(destOf(ParamId::drive)).timing == ModTiming::block &&
              modDestInfo(destOf(ParamId::drive)).reach == 0.5);

using ModRoute = hba::core::ModRoute<ModSource, ModDest>;

// Sixteen slots: every factory preset's macros route here, with room left for the player.
inline constexpr int kModSlotCount = 16;
// What every factory preset leaves free for the player (its macros' routes are written by tools/assign_macros.py).
inline constexpr int kFreeSlotsInFactoryPresets = 3;
using ModRoutes = std::array<ModRoute, kModSlotCount>;

// The route every patch starts with (slot 0): Velocity to Force at full depth through the map "full velocity
// sends 0" [(0, -1), (1, 0)], so a hit's Force (1 at rest) is exactly its velocity. Visible and editable like any
// route: remove it and every hit plays at full force.
inline ModRoute velocityForceRoute() noexcept {
    return {ModSource::velocity, destOf(ParamId::force), 1.0f,
            hba::dsp::maps::make(
                {{0.0f, -1.0f, 0.0f, hba::dsp::Segment::line}, {1.0f, 0.0f, 0.0f, hba::dsp::Segment::line}})};
}
// The matrix of a new patch, an Init, a starting point and a preset written without one.
inline ModRoutes defaultRoutes() noexcept {
    ModRoutes routes{};
    routes[0] = velocityForceRoute();
    return routes;
}

// The macros' names, the user's or the preset's. An empty one names itself after what it moves.
using MacroNames = std::array<std::string, kMacroCount>;
MacroNames defaultMacroNames();

// The current value of every source, -1..1 or 0..1 (see ModSourceInfo).
using ModSourceValues = std::array<double, kModSourceCount>;

// The drawn curves: Env 1, Env 2 (one-shots, played once from the hit and held at their last point) and
// the LFO's (played when its shape is Custom).
enum class ModCurve : std::uint8_t { env1, env2, lfo, count };
inline constexpr int kModCurveCount = static_cast<int>(ModCurve::count);
inline constexpr std::array<std::string_view, kModCurveCount> kModCurveNames{"Env 1", "Env 2", "LFO"};
using ModCurves = std::array<hba::dsp::Curve, kModCurveCount>;
ModCurves defaultModCurves();

// The Note source for a MIDI note: 0 at C4 (60), -1 at C2 (36) and below, 1 at C6 (84) and above. A route
// from Note to Body Hz (two octaves' reach) at amount 1 tracks the keyboard exactly.
inline double noteSourceValue(double note) noexcept HBA_NONBLOCKING {
    return std::clamp((note - 60.0) / 24.0, -1.0, 1.0);
}

// The Random source for hit number `hit`: a fixed sequence, so a render is the same every time.
inline double randomSourceValue(std::uint32_t hit) noexcept HBA_NONBLOCKING {
    return static_cast<double>(hba::dsp::laneHash(hit * 0x9e3779b9U + 0x5bd1e995U)) / 2147483647.5 - 1.0;
}

// A one-shot envelope's phase (0..1) `seconds` after its hit, for a curve `timeMs` long: the shared lane
// machinery's 1-Shot mode, its clock counting seconds.
inline double envelopePhase(double seconds, double timeMs) noexcept HBA_NONBLOCKING {
    hba::dsp::LaneConfig cfg;
    cfg.mode = hba::dsp::LaneMode::oneShot;
    hba::dsp::LaneClock clock;
    clock.notePpq = seconds;
    return hba::dsp::laneOneShotPhase(cfg, std::max(1.0e-4, timeMs * 0.001), clock);
}
// The envelope's level at that phase: its curve, held at its first point before it and its last after.
inline double envelopeValue(const hba::dsp::Curve& curve, double phase) noexcept HBA_NONBLOCKING {
    return static_cast<double>(hba::dsp::evaluateOneShot(curve, phase));
}

// The LFO as the shared lane machinery plays it, from the parameters.
inline hba::dsp::LaneConfig lfoConfig(const Params& p) noexcept HBA_NONBLOCKING {
    hba::dsp::LaneConfig cfg;
    cfg.on = true;
    cfg.rateIndex = std::clamp(p.choice(ParamId::lfoRate), 0, static_cast<int>(hba::dsp::kLaneRateLabels.size()) - 1);
    cfg.phaseDeg = static_cast<double>(p.real(ParamId::lfoPhase));
    cfg.depth = 1.0;
    cfg.shape = std::clamp(p.choice(ParamId::lfoShape), 0, static_cast<int>(hba::dsp::LaneWaveform::drift));
    switch (static_cast<LfoMode>(std::clamp(p.choice(ParamId::lfoMode), 0, 3))) {
    case LfoMode::sync:
        cfg.mode = hba::dsp::LaneMode::sync;
        break;
    case LfoMode::retrig:
        cfg.mode = hba::dsp::LaneMode::retrig;
        break;
    case LfoMode::free:
        cfg.mode = hba::dsp::LaneMode::freeRun;
        break;
    case LfoMode::freeRetrig:
        cfg.mode = hba::dsp::LaneMode::freeRetrig;
        break;
    }
    cfg.hz = static_cast<double>(p.real(ParamId::lfoHz));
    cfg.rates = hba::dsp::kLaneRateQuarters;
    return cfg;
}

// Every destination's route sum for `values`, and each route's send in `sends`.
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes, const ModSourceValues& values,
                                                 std::array<float, kModSlotCount>& sends) noexcept HBA_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, values, kModSources, sends);
}
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes,
                                                 const ModSourceValues& values) noexcept HBA_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, values, kModSources);
}

// The parameters as the routes move them for `values` (wrapping ones shown wrapped), before the
// performance parameters' own moves (sb/performance.h).
inline Params modulated(const Params& params, const ModRoutes& routes, const ModSourceValues& values) noexcept {
    return hba::core::modulatedParams(params, kModDests, modSums(routes, values));
}

// Sources as they sit before anything plays: no hit (envelopes, velocity, note, LFO and Random at 0), the
// macros where `params` has them.
inline ModSourceValues restingSources(const Params& params) noexcept {
    ModSourceValues s{};
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
    return s;
}

} // namespace sb
