// SPDX-License-Identifier: AGPL-3.0-or-later
// Datum's modulation matrix on the studio's shared one (hba/core/modulation.h): the sources a kick has
// (two drawn envelopes and Velocity, Note and Random, all per hit; an LFO; the eight macros), the
// destinations derived from the parameter table, and sixteen routes. The engine that applies a route and
// the editor that draws it read this one definition.
#pragma once

#include "dt/params.h"

#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace dt {

enum class ModSource : std::uint8_t {
    off,
    env1,     // Env 1: a drawn one-shot curve, restarted by every hit, times its depth
    env2,     // Env 2
    lfo,      // the LFO, times its depth
    velocity, // the hit's velocity, 0..1
    note,     // the hit's note: 0 at MIDI 36, -1 at MIDI 0, 1 at MIDI 72 and above
    random,   // one level per hit, -1..1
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

constexpr ModSource macroSource(int macro) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + macro);
}

struct ModSourceInfo {
    std::string_view name;
    bool bipolar = false; // -1..1; otherwise 0..1
    bool perHit = false;  // each voice has its own value (set or restarted by its hit)
};

// The polarity table the engine and the editor both read.
inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", false, false},
    {"Env 1", true, true},
    {"Env 2", true, true},
    {"LFO", true, false},
    {"Velocity", false, true},
    {"Note", true, true},
    {"Random", true, true},
    {"Macro 1", false, false},
    {"Macro 2", false, false},
    {"Macro 3", false, false},
    {"Macro 4", false, false},
    {"Macro 5", false, false},
    {"Macro 6", false, false},
    {"Macro 7", false, false},
    {"Macro 8", false, false},
}};

constexpr const ModSourceInfo& modSourceInfo(ModSource source) noexcept {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1)];
}
std::optional<ModSource> findModSource(std::string_view name);

// The destinations: every continuous parameter the table does not keep out of reach, in table order.
enum class ModDest : std::uint8_t {};
using ModDestInfo = hba::core::ModDestInfo<ParamId>;
inline constexpr int kModDestCount = hba::core::countModDests(kParamSpecs);
inline constexpr auto kModDests = hba::core::makeModDests<kModDestCount, ParamId>(kParamSpecs);
inline constexpr auto kModDestIndex = hba::core::makeModDestIndex(kParamSpecs);
static_assert(kModDestCount < 256, "ModDest is a byte");

constexpr const ModDestInfo& modDestInfo(ModDest dest) noexcept {
    return kModDests[std::min(static_cast<std::size_t>(dest), kModDests.size() - 1)];
}
constexpr std::optional<ModDest> modDestFor(ParamId id) noexcept {
    if (id >= ParamId::count)
        return std::nullopt;
    const int index = kModDestIndex[static_cast<std::size_t>(id)];
    if (index < 0)
        return std::nullopt;
    return static_cast<ModDest>(index);
}

// The editor's destination groups.
enum class DestGroup : std::uint8_t { core, impact, shape, master };
inline constexpr std::array<std::string_view, 4> kDestGroupNames{"Core", "Impact", "Shape", "Master"};
constexpr DestGroup destGroup(ParamId id) noexcept {
    switch (spec(id).section) {
    case Section::impact:
        return DestGroup::impact;
    case Section::shape:
        return DestGroup::shape;
    case Section::master:
        return DestGroup::master;
    case Section::macro:
    case Section::core:
    case Section::compose:
    case Section::modulators:
    case Section::setup:
        break;
    }
    return DestGroup::core;
}

static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::coreTopology) && !modDestFor(ParamId::quality) &&
                  !modDestFor(ParamId::env1Time) && !modDestFor(ParamId::humanize),
              "macros, choices, setup and modulator settings are not destinations");
static_assert(modDestInfo(*modDestFor(ParamId::tuneHz)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::tuneHz)).reach == 1.0 &&
              modDestInfo(*modDestFor(ParamId::tuneHz)).timing == ModTiming::hit);
static_assert(modDestInfo(*modDestFor(ParamId::startPhase)).scale == ModScale::wrap &&
              modDestInfo(*modDestFor(ParamId::phaseRotate)).timing == ModTiming::block);
static_assert(modDestInfo(*modDestFor(ParamId::force)).reach == 1.0 &&
              modDestInfo(*modDestFor(ParamId::beaterTone)).reach == 2.0);

using ModRoute = hba::core::ModRoute<ModSource, ModDest>;
// Sixteen slots: the default routes take three, leaving the macros and the player room.
inline constexpr int kModSlotCount = 16;
// What every factory preset leaves free for the player (its macros' routes are written by tools/assign_macros.py).
inline constexpr int kFreeSlotsInFactoryPresets = 3;
using ModRoutes = std::array<ModRoute, kModSlotCount>;
// The macros' names, the preset's or the user's.
using MacroNames = std::array<std::string, kMacroCount>;
// The current value of every source, -1..1 or 0..1 (see kModSources).
using ModSourceValues = std::array<double, kModSourceCount>;

// The Note source for a MIDI note: 0 at 36, -1 at 0, 1 at 72 and above.
constexpr double noteSourceValue(int note) noexcept {
    return std::clamp((static_cast<double>(note) - 36.0) / 36.0, -1.0, 1.0);
}

// The response every default Velocity route has: a full-velocity hit sends nothing and a softer one less
// (the source minus 1), so a parameter's value is what a full-velocity hit plays.
hba::dsp::MapCurve fullVelocityMap() noexcept;
ModRoute velocityRoute(ParamId dest, float amount) noexcept;

// Datum 1.x's hidden velocity laws as routes. Force: 1.x's Vel Punch of v lowered the sweep, the Twin-T
// strike and the click by 0.55 x v x (1 - velocity): a Force route of 0.55 x v.
constexpr float forceAmountForVelToPunch(float velToPunch) noexcept { return 0.55f * velToPunch; }
inline constexpr float kDefaultVelToPunch = 0.55f;
// Beater tone: down one octave at the softest hit (1.x: x(0.65 + 0.65 velocity), x0.5 at the softest).
inline constexpr float kBeaterVelocityAmount = 0.5f;
// Noise tone: down log2(1.2 / 0.55) = 1.126 octaves at the softest (1.x: x(0.55 + 0.65 velocity)).
inline constexpr float kNoiseVelocityAmount = 0.562765f;

// The routes a new Datum (and a 1.x preset) starts with: Velocity on Force, Beater tone and Noise tone.
ModRoutes defaultRoutes(float velToPunch = kDefaultVelToPunch) noexcept;
// Eight placeholders until a preset names its macros.
MacroNames defaultMacroNames();

// What a route sends its destination for `sources`: its source through its map, times its amount.
inline double routeSend(const ModRoute& route, const ModSourceValues& sources) noexcept DT_NONBLOCKING {
    return hba::core::routeSend(route, sources, kModSources);
}

// Every destination's route sum for `sources`, each route's send in `sends`.
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes, const ModSourceValues& sources,
                                                 std::array<float, kModSlotCount>& sends) noexcept DT_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources, sends);
}
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes,
                                                 const ModSourceValues& sources) noexcept DT_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources);
}

// The parameters as the routes move them for `sources`, wrapping destinations shown wrapped: what a
// control's modulation ring shows.
inline Params modulated(const Params& params, const ModRoutes& routes, const ModSourceValues& sources) noexcept {
    return hba::core::modulatedParams(params, kModDests, modSums(routes, sources));
}

// The velocity of every hit Datum strikes for itself: Strike, the pictures, the WAV export, the hit picture, the
// Sub-Link solver's default and auto-align. One value, so the WAV dragged out is the hit the editor shows.
inline constexpr float kFullVelocity = 1.0f;

// Sources as they sit at a hit's first sample before anything moves: the hit's velocity and note, the
// envelopes at their start (`env1`, `env2`), the LFO and Random at zero, the macros where `params` has them.
ModSourceValues restingSources(const Params& params, double velocity = kFullVelocity, int note = 36, double env1 = 0.0,
                               double env2 = 0.0) noexcept;

} // namespace dt
