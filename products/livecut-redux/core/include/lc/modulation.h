// SPDX-License-Identifier: GPL-3.0-or-later
// Livecut Redux's modulation matrix on the studio's shared one (hba/core/modulation.h): its sources (the two
// Motion modulators, where the phrase is, a random level per phrase, the mod wheel, pressure and slide, and the
// eight macros), the destinations derived from the parameter table, and sixteen routes. The engine that applies a
// route and the editor that draws it read this one definition.
//
// When a route is read (lc/params.h): a destination marked ModTiming::hit is read once at the start of each block
// of cuts, with every source taken at that block's own position (blockSources); one marked block is read once per
// processing block, with the sources as they stand. Each route's response map is evaluated exactly
// (hba::dsp::mapSource).
#pragma once

#include "lc/params.h"

#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lc {

enum class ModSource : std::uint8_t {
    off,
    mod1, // the Motion modulators: their shape times their depth, -1..1
    mod2,
    phrase,   // how far through its phrase a block starts, 0..1 (0 on the phrase's first block)
    random,   // a level drawn for each phrase from the seed and its bar, -1..1: the same every pass
    wheel,    // CC1
    pressure, // channel aftertouch
    slide,    // CC74: 0 at 64, -1..1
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
    std::string_view name; // menus and presets
    std::string_view tag;  // the source strip's short label, and after a control's name
    bool bipolar = false;  // -1..1; otherwise 0..1
};

// The polarity table the engine and the editor both read.
inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},
    {"Mod 1", "M1", true},
    {"Mod 2", "M2", true},
    {"Phrase", "Phr", false},
    {"Random", "Rnd", true},
    {"Wheel", "Whl", false},
    {"Pressure", "AT", false},
    {"Slide", "Sld", true},
    {"Macro 1", "1", false},
    {"Macro 2", "2", false},
    {"Macro 3", "3", false},
    {"Macro 4", "4", false},
    {"Macro 5", "5", false},
    {"Macro 6", "6", false},
    {"Macro 7", "7", false},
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

static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::procedure) && !modDestFor(ParamId::seed) &&
                  !modDestFor(ParamId::held) && !modDestFor(ParamId::mod1Rate),
              "macros, choices, toggles and the seed are not destinations");
static_assert(modDestInfo(*modDestFor(ParamId::filterCutoff)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::filterCutoff)).reach == 3.0);
static_assert(modDestInfo(*modDestFor(ParamId::stutter)).timing == ModTiming::hit &&
              modDestInfo(*modDestFor(ParamId::mix)).timing == ModTiming::block);

using ModRoute = hba::core::ModRoute<ModSource, ModDest>;
// Sixteen slots: a factory preset's macros take at most thirteen, leaving the player at least three.
inline constexpr int kModSlotCount = 16;
inline constexpr int kFreeSlotsInFactoryPresets = 3;
using ModRoutes = std::array<ModRoute, kModSlotCount>;
using MacroNames = std::array<std::string, kMacroCount>;
// The current value of every source, -1..1 or 0..1 (see kModSources).
using ModSourceValues = std::array<double, kModSourceCount>;

// A route from `source` to `param` (which must be a destination).
ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map = {}) noexcept;

// What a route sends its destination for `sources`: its source through its map, times its amount.
inline double routeSend(const ModRoute& route, const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    return hba::core::routeSend(route, sources, kModSources);
}
// Every destination's route sum for `sources`, each route's send in `sends`.
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes, const ModSourceValues& sources,
                                                 std::array<float, kModSlotCount>& sends) noexcept HBA_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources, sends);
}
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes,
                                                 const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources);
}
// `params` with every destination of timing `timing` moved by `sums`, as the engine plays it (kept in range).
// The others are left as they are.
inline Params applySums(const Params& params, const std::array<double, kModDestCount>& sums,
                        ModTiming timing) noexcept HBA_NONBLOCKING {
    Params out = params;
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        if (info.timing != timing || sums[d] == 0.0)
            continue;
        out[info.param] =
            static_cast<float>(hba::core::applyModulation(info, static_cast<double>(params[info.param]), sums[d]));
    }
    return out;
}
// Every destination moved by `sums`.
inline Params applySums(const Params& params, const std::array<double, kModDestCount>& sums) noexcept HBA_NONBLOCKING {
    return applySums(applySums(params, sums, ModTiming::hit), sums, ModTiming::block);
}

// The parameters as the routes move them for `sources`, wrapping destinations shown wrapped: what a control's
// modulation ring shows.
inline Params modulated(const Params& params, const ModRoutes& routes, const ModSourceValues& sources) noexcept {
    return hba::core::modulatedParams(params, kModDests, modSums(routes, sources));
}

// The Random source's level for the phrase that starts on `bar` with seed `seed`: a hash of both, so a looped
// region draws the same level every pass, -1..1.
constexpr double phraseRandomLevel(std::uint32_t seed, std::int64_t bar) noexcept {
    const auto mixed = static_cast<std::uint32_t>(static_cast<std::uint64_t>(bar) * 0x9e3779b97f4a7c15ULL >> 32) ^
                       (seed * 0x85ebca6bU) ^ 0x27d4eb2fU;
    return static_cast<double>(hba::dsp::laneHash(mixed)) / 2147483647.5 - 1.0;
}

// The sources a new instance starts with: the macros where `params` holds them, everything else at 0.
ModSourceValues restingSources(const Params& params) noexcept;

// Routes and macro names a new Livecut starts with: none, and empty names (the editor names a macro after what it
// moves).
ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames();

} // namespace lc
