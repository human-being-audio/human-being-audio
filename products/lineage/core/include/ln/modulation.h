// SPDX-License-Identifier: AGPL-3.0-or-later
// Lineage 2.0 modulation matrix: 20 sources (6 modulators, 6 expression, 8 macros),
// every continuous parameter as a destination, 32 route slots with per-route MapCurve responses.
#pragma once

#include "ln/curve.h"
#include "ln/params.h"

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

namespace ln {

enum class ModSource : std::uint8_t {
    off,
    mod1,
    mod2,
    mod3,
    mod4,
    mod5,
    mod6,
    velocity,
    note,     // 0 at MIDI 36, -1 at MIDI 0, +1 at MIDI 72
    wheel,    // CC1
    pressure, // aftertouch / channel pressure
    slide,    // CC74 / MPE slide: 0 at 64
    random,   // deterministic per-note random level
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
    bool bipolar = false;
};
inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", false},      {"Mod 1", true},    {"Mod 2", true},     {"Mod 3", true},    {"Mod 4", true},
    {"Mod 5", true},     {"Mod 6", true},    {"Velocity", false}, {"Note", true},     {"Wheel", false},
    {"Pressure", false}, {"Slide", true},    {"Random", true},    {"Macro 1", false}, {"Macro 2", false},
    {"Macro 3", false},  {"Macro 4", false}, {"Macro 5", false},  {"Macro 6", false}, {"Macro 7", false},
    {"Macro 8", false},
}};
constexpr const ModSourceInfo& modSourceInfo(ModSource source) {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1)];
}
std::optional<ModSource> findModSource(std::string_view name);

constexpr ModScale modScaleOf(const ParamSpec& s) {
    if (s.kind != ParamKind::continuous || s.mod == ModScale::none)
        return ModScale::none;
    if (s.mod != ModScale::automatic)
        return s.mod;
    if (s.skew == 0.0f)
        return ModScale::octaves;
    return s.unit == Unit::degrees ? ModScale::wrap : ModScale::linear;
}

namespace detail {
constexpr int countModDests() {
    int n = 0;
    for (const auto& s : kParams)
        n += modScaleOf(s) != ModScale::none ? 1 : 0;
    return n;
}
} // namespace detail
inline constexpr int kModDestCount = detail::countModDests();

enum class ModDest : std::uint8_t {};

struct ModDestInfo {
    ParamId param = ParamId::count;
    ModScale scale = ModScale::none;
    double reach = 0.0;
};

namespace detail {
constexpr std::array<ModDestInfo, kModDestCount> makeModDests() {
    std::array<ModDestInfo, kModDestCount> out{};
    std::size_t n = 0;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& s = kParams[i];
        const ModScale scale = modScaleOf(s);
        if (scale == ModScale::none)
            continue;
        const double half = 0.5 * (static_cast<double>(s.max) - static_cast<double>(s.min));
        const double reach = s.modReach > 0.0f            ? static_cast<double>(s.modReach)
                             : scale == ModScale::octaves ? 2.0
                                                          : half;
        out[n++] = {static_cast<ParamId>(i), scale, reach};
    }
    return out;
}
constexpr std::array<int, kParamCount> makeModDestIndex() {
    std::array<int, kParamCount> out{};
    out.fill(-1);
    int n = 0;
    for (std::size_t i = 0; i < kParams.size(); ++i)
        if (modScaleOf(kParams[i]) != ModScale::none)
            out[i] = n++;
    return out;
}
} // namespace detail

inline constexpr std::array<ModDestInfo, kModDestCount> kModDests = detail::makeModDests();
inline constexpr std::array<int, kParamCount> kModDestIndex = detail::makeModDestIndex();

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
static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::coreMode) && !modDestFor(ParamId::padX));
static_assert(modDestInfo(*modDestFor(ParamId::filt1Hz)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::filt1Hz)).reach == 3.0);
static_assert(modDestInfo(*modDestFor(ParamId::subPhase)).scale == ModScale::wrap &&
              modDestInfo(*modDestFor(ParamId::subPhase)).reach == 180.0);

inline double modDomain(const ModDestInfo& info, double base) noexcept HBA_NONBLOCKING {
    const auto& s = spec(info.param);
    const double value = std::clamp(base, static_cast<double>(s.min), static_cast<double>(s.max));
    return info.scale == ModScale::octaves ? std::log2(value) : value;
}

inline double fromModDomain(const ModDestInfo& info, double domain, double sum) noexcept HBA_NONBLOCKING {
    const auto& s = spec(info.param);
    const double moved = domain + info.reach * sum;
    switch (info.scale) {
    case ModScale::octaves:
        return std::clamp(std::exp2(moved), static_cast<double>(s.min), static_cast<double>(s.max));
    case ModScale::wrap:
        return moved;
    case ModScale::linear:
    case ModScale::automatic:
    case ModScale::none:
        break;
    }
    return std::clamp(moved, static_cast<double>(s.min), static_cast<double>(s.max));
}

inline double applyModulation(const ModDestInfo& info, double base, double sum) noexcept HBA_NONBLOCKING {
    if (sum == 0.0) {
        const auto& s = spec(info.param);
        return std::clamp(base, static_cast<double>(s.min), static_cast<double>(s.max));
    }
    return fromModDomain(info, modDomain(info, base), sum);
}

inline double displayValue(const ModDestInfo& info, double value) noexcept HBA_NONBLOCKING {
    if (info.scale != ModScale::wrap)
        return value;
    const auto& s = spec(info.param);
    const double range = static_cast<double>(s.max) - static_cast<double>(s.min);
    return s.min + (value - s.min) - range * std::floor((value - s.min) / range);
}

struct ModRoute {
    ModSource source = ModSource::off;
    ModDest dest{};
    float amount = 0.0f;
    MapCurve map{};

    constexpr bool active() const { return source != ModSource::off && source < ModSource::count && amount != 0.0f; }
    bool operator==(const ModRoute&) const = default;
};

inline constexpr int kModSlotCount = 32;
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

static_assert(std::is_trivially_copyable_v<ModulationState>, "ModulationState must cross TelemetryChannel by copy");

inline double routeSend(const ModRoute& route, const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    if (!route.active())
        return 0.0;
    const auto source = static_cast<std::size_t>(route.source);
    return hba::dsp::mapSource(route.map, sources[source], kModSources[source].bipolar) *
           static_cast<double>(route.amount);
}

inline std::array<double, kModDestCount> modSums(const ModRoutes& routes, const ModSourceValues& sources,
                                                 std::array<float, kModSlotCount>& sends) noexcept HBA_NONBLOCKING {
    std::array<double, kModDestCount> sum{};
    for (std::size_t r = 0; r < routes.size(); ++r) {
        const auto& route = routes[r];
        const double send = routeSend(route, sources);
        sends[r] = static_cast<float>(send);
        if (route.active())
            sum[std::min(static_cast<std::size_t>(route.dest), sum.size() - 1)] += send;
    }
    return sum;
}

inline std::array<double, kModDestCount> modSums(const ModRoutes& routes,
                                                 const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    std::array<float, kModSlotCount> sends{};
    return modSums(routes, sources, sends);
}

inline Params modulated(const Params& params, const ModRoutes& routes, const ModSourceValues& sources) noexcept {
    Params out = params;
    const auto sum = modSums(routes, sources);
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        out[info.param] = static_cast<float>(displayValue(info, applyModulation(info, params[info.param], sum[d])));
    }
    return out;
}

inline double noteSourceValue(double note) noexcept HBA_NONBLOCKING {
    return std::clamp((note - 36.0) / 36.0, -1.0, 1.0);
}

inline ModSourceValues restingSources(const Params& params, double velocity = 1.0, int note = 29) noexcept {
    ModSourceValues s{};
    s[static_cast<std::size_t>(ModSource::velocity)] = std::clamp(velocity, 0.0, 1.0);
    s[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(note);
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = params[macroParam(k)];
    return s;
}

ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames() noexcept;

} // namespace ln
