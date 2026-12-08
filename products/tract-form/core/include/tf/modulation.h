// SPDX-License-Identifier: AGPL-3.0-or-later
// The modulation matrix: sources, destinations and routes. Every continuous parameter is a destination,
// and how far a route moves it comes from the parameter table, so the engine that applies a route and
// the interface that draws it read one definition.
#pragma once

#include "tf/curve.h"
#include "tf/params.h"

#include <hba/core/modulation.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

namespace tf {

enum class ModSource : std::uint8_t {
    off,
    mod1,
    mod2,
    mod3,
    mod4,
    mod5,
    mod6,
    filterEnv, // Env 2 (dedicated Filter / Tract ADSR), 0..1
    padX,      // Hero X/Y horizontal axis (Morph X), 0..1
    padY,      // Hero X/Y vertical axis (Morph Y), 0..1
    velocity,
    note,     // the note's pitch: 0 at MIDI 36, -1 at MIDI 0, 1 at MIDI 72
    wheel,    // CC1
    pressure, // channel or polyphonic aftertouch, or MPE pressure on the sounding note's channel
    slide,    // CC74 or MPE slide: 0 at 64
    random,   // one level per note, seeded from the note and the note count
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

constexpr ModSource modulatorSource(int mod) { return static_cast<ModSource>(static_cast<int>(ModSource::mod1) + mod); }
constexpr ModSource macroSource(int macro) {
    return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + macro);
}

struct ModSourceInfo {
    std::string_view name;
    bool bipolar = false; // -1..1; otherwise 0..1
};
inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", false},      {"Mod 1", true},    {"Mod 2", true},    {"Mod 3", true},     {"Mod 4", true},
    {"Mod 5", true},     {"Mod 6", true},    {"Env 2", false},   {"Pad X", false},    {"Pad Y", false},
    {"Velocity", false}, {"Note", true},     {"Wheel", false},   {"Pressure", false}, {"Slide", true},
    {"Random", true},    {"Macro 1", false}, {"Macro 2", false}, {"Macro 3", false},  {"Macro 4", false},
    {"Macro 5", false},  {"Macro 6", false}, {"Macro 7", false}, {"Macro 8", false},
}};
constexpr const ModSourceInfo& modSourceInfo(ModSource source) {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1)];
}
std::optional<ModSource> findModSource(std::string_view name);

using hba::core::modScaleOf;
enum class ModDest : std::uint8_t {};
using ModDestInfo = hba::core::ModDestInfo<ParamId>;
inline constexpr int kModDestCount = hba::core::countModDests(kParams);
inline constexpr auto kModDests = hba::core::makeModDests<kModDestCount, ParamId>(kParams);
inline constexpr auto kModDestIndex = hba::core::makeModDestIndex(kParams);

constexpr const ModDestInfo& modDestInfo(ModDest dest) {
    return kModDests[std::min(static_cast<std::size_t>(dest), kModDests.size() - 1)];
}
constexpr std::optional<ModDest> modDestFor(ParamId id) {
    const int index = kModDestIndex[std::min(static_cast<std::size_t>(id), kModDestIndex.size() - 1)];
    if (id >= ParamId::count || index < 0)
        return std::nullopt;
    return static_cast<ModDest>(index);
}

static_assert(kModDestCount < 256, "ModDest is a byte");
static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::mod1Hz) && !modDestFor(ParamId::foldType));
static_assert(modDestInfo(*modDestFor(ParamId::cutoff)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::cutoff)).reach == 4.0);
static_assert(modDestInfo(*modDestFor(ParamId::morphX)).reach == 0.5 &&
              modDestInfo(*modDestFor(ParamId::fit)).scale == ModScale::wrap &&
              modDestInfo(*modDestFor(ParamId::fit)).reach == 180.0);

using hba::core::applyModulation;
using hba::core::displayValue;
using hba::core::fromModDomain;
using hba::core::modDomain;

using ModRoute = hba::core::ModRoute<ModSource, ModDest>;

inline constexpr int kModSlotCount = 48;
using ModRoutes = std::array<ModRoute, kModSlotCount>;
using MacroNames = std::array<std::string, kMacroCount>;
using ModSourceValues = std::array<double, kModSourceCount>;

struct ModulationState {
    std::array<float, kModCount> modValue{};
    std::array<float, kModCount> modPhase{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    std::array<float, kParamCount> effective{};
};

static_assert(std::is_trivially_copyable_v<ModulationState>, "the engine hands it to the interface by copy");

inline double routeSend(const ModRoute& route, const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    return hba::core::routeSend(route, sources, kModSources);
}

inline std::array<double, kModDestCount> modSums(const ModRoutes& routes, const ModSourceValues& sources,
                                                 std::array<float, kModSlotCount>& sends) noexcept HBA_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources, sends);
}

inline std::array<double, kModDestCount> modSums(const ModRoutes& routes,
                                                 const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources);
}

inline Params modulated(const Params& params, const ModRoutes& routes, const ModSourceValues& sources) noexcept {
    return hba::core::modulatedParams(params, kModDests, modSums(routes, sources));
}

inline double noteSourceValue(double midiNote) noexcept HBA_NONBLOCKING {
    return std::clamp((midiNote - 36.0) / 36.0, -1.0, 1.0);
}

inline ModSourceValues restingSources(const Params& params, double velocity = 1.0, int note = 36) noexcept {
    ModSourceValues s{};
    s[static_cast<std::size_t>(ModSource::velocity)] = std::clamp(velocity, 0.0, 1.0);
    s[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(note);
    s[static_cast<std::size_t>(ModSource::padX)] = std::clamp(static_cast<double>(params[ParamId::morphX]), 0.0, 1.0);
    s[static_cast<std::size_t>(ModSource::padY)] = std::clamp(static_cast<double>(params[ParamId::morphY]), 0.0, 1.0);
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = params[macroParam(k)];
    return s;
}

ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames() noexcept;

} // namespace tf
