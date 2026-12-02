// SPDX-License-Identifier: AGPL-3.0-or-later
// Prism Vein's modulation matrix on the studio's shared one (hba/core/modulation.h): its sources (the four Motion
// modulators; what an effect hears: the input's level, the sidechain's level and the shield's transients; the MIDI
// it is played with: velocity, the chord's key, the wheel and pressure; Random, drawn anew at every chord; and the
// eight macros), the destinations derived from the parameter table, and 32 routes. The engine that applies a route
// and the editor that draws it read this one definition.
//
// The matrix is read once per 32-sample control tick (every destination is ModTiming::block), with each route's
// response map evaluated exactly (hba::dsp::mapSource).
#pragma once

#include "pv/params.h"

#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace pv {

enum class ModSource : std::uint8_t {
    off,
    mod1, // the Motion modulators: their shape times their depth, -1..1
    mod2,
    mod3,
    mod4,
    input,     // the input's level (pv/resonator.h levelSource), 0..1
    sidechain, // the sidechain's level, the same way (0 with none connected)
    transient, // the shield's detector: how much of the sound is a hit right now, 0..1
    velocity,  // the last MIDI note's velocity (0 before any), 0..1
    key,       // the chord's root as played: 0 at C3 (MIDI 48), -1 two octaves down, 1 two up
    wheel,     // CC1
    pressure,  // channel aftertouch
    random,    // a level drawn at every chord change (progression or MIDI), -1..1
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

constexpr ModSource modulatorSource(int mod) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::mod1) + std::clamp(mod, 0, kModCount - 1));
}
constexpr ModSource macroSource(int macro) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}

struct ModSourceInfo {
    std::string_view name;
    std::string_view tag; // the source strip's short label
    bool bipolar = false; // -1..1; otherwise 0..1
};

// The polarity table the engine and the editor both read.
inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},         {"Mod 1", "M1", true},   {"Mod 2", "M2", true},      {"Mod 3", "M3", true},
    {"Mod 4", "M4", true},      {"Input", "In", false},  {"Sidechain", "SC", false}, {"Transient", "Hit", false},
    {"Velocity", "Vel", false}, {"Key", "Key", true},    {"Wheel", "Whl", false},    {"Pressure", "AT", false},
    {"Random", "Rnd", true},    {"Macro 1", "1", false}, {"Macro 2", "2", false},    {"Macro 3", "3", false},
    {"Macro 4", "4", false},    {"Macro 5", "5", false}, {"Macro 6", "6", false},    {"Macro 7", "7", false},
    {"Macro 8", "8", false},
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

static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::engine) && !modDestFor(ParamId::bands) &&
                  !modDestFor(ParamId::freeze) && !modDestFor(ParamId::quality) && !modDestFor(ParamId::mod1Rate),
              "macros, choices, toggles and the band count are not destinations");
static_assert(modDestInfo(*modDestFor(ParamId::decay)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::decay)).reach == 3.0);
static_assert(modDestInfo(*modDestFor(ParamId::shift)).scale == ModScale::linear &&
              modDestInfo(*modDestFor(ParamId::shift)).reach == 12.0);
static_assert(modDestInfo(*modDestFor(ParamId::mod1Phase)).scale == ModScale::wrap &&
              modDestInfo(*modDestFor(ParamId::mod1Speed)).scale == ModScale::octaves);

using ModRoute = hba::core::ModRoute<ModSource, ModDest>;
// Thirty-two slots: a factory preset's own routes and its macros take up to 28, leaving the player at least 4.
inline constexpr int kModSlotCount = 32;
using ModRoutes = std::array<ModRoute, kModSlotCount>;
using MacroNames = std::array<std::string, kMacroCount>;
// The current value of every source, -1..1 or 0..1 (see kModSources).
using ModSourceValues = std::array<double, kModSourceCount>;

// The Key source for the chord's root (MIDI note): 0 at C3, -1 at C1, 1 at C5.
constexpr double keySourceValue(double note) noexcept { return std::clamp((note - 48.0) / 24.0, -1.0, 1.0); }

// A route from `source` to `param` (which must be a destination).
ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map = {}) noexcept;
// The response that reads a bipolar source as 0..1: its lowest point sends nothing, its highest the whole amount.
hba::dsp::MapCurve unipolarMap() noexcept;

// What a new Prism Vein starts with (the Init preset): Mod 1 breathing the Color, the wheel on Talk, pressure on Spin,
// and eight macros (Bright, Ring, Stretch, Growl, Punch, Spin, Shift, Width).
ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames();

// What a route sends its destination for `sources`: its source through its map, times its amount.
inline double routeSend(const ModRoute& route, const ModSourceValues& sources) noexcept PV_NONBLOCKING {
    return hba::core::routeSend(route, sources, kModSources);
}
// Every destination's route sum for `sources`, each route's send in `sends`.
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes, const ModSourceValues& sources,
                                                 std::array<float, kModSlotCount>& sends) noexcept PV_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources, sends);
}
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes,
                                                 const ModSourceValues& sources) noexcept PV_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources);
}
// `params` with every destination moved by `sums`, as the engine plays it (kept in range; a wrapping one left
// unwrapped).
inline Params applySums(const Params& params, const std::array<double, kModDestCount>& sums) noexcept PV_NONBLOCKING {
    Params out = params;
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        out[info.param] =
            static_cast<float>(hba::core::applyModulation(info, static_cast<double>(params[info.param]), sums[d]));
    }
    return out;
}
// The parameters as the routes move them for `sources`, wrapping destinations shown wrapped: what a control's
// modulation ring shows.
inline Params modulated(const Params& params, const ModRoutes& routes, const ModSourceValues& sources) noexcept {
    return hba::core::modulatedParams(params, kModDests, modSums(routes, sources));
}

// Sources at rest: nothing heard, no MIDI, the modulators and Random at 0, the macros where they are set, Key at
// `rootNote`.
ModSourceValues restingSources(const Params& params, int rootNote = 53) noexcept;

// The Random source's level for the `count`-th chord change (what the engine draws).
double chordRandomLevel(std::uint32_t count) noexcept PV_NONBLOCKING;

} // namespace pv
