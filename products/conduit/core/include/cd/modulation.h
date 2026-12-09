// SPDX-License-Identifier: AGPL-3.0-or-later
// Conduit modulation matrix: the sources, every continuous parameter as a destination, and the route slots with
// per-route MapCurve responses.
#pragma once

#include "cd/curve.h"
#include "cd/params.h"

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

namespace cd {

enum class ModSource : std::uint8_t {
    off,
    mod1,
    mod2,
    mod3,
    mod4,
    mod5,
    mod6,
    keyEnv,    // Live Key/Sidechain envelope follower (0..1)
    collision, // Live peak Bark spectral collision pressure (0..1)
    phaseErr,  // Live normalized sub phase error (-1..+1 = -180..+180 deg)
    centroid,  // Live input spectral centroid (0..1)
    flux,      // Live input spectral onset flux (0..1)
    wheel,     // MIDI CC1 (0..1)
    pressure,  // MIDI channel pressure / aftertouch (0..1)
    note,      // MIDI note (-1 at C0, 0 at C3, +1 at C6)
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
    {"Off", false},      {"Mod 1", true},    {"Mod 2", true},    {"Mod 3", true},      {"Mod 4", true},
    {"Mod 5", true},     {"Mod 6", true},    {"Key Env", false}, {"Collision", false}, {"Phase Err", true},
    {"Centroid", false}, {"Flux", false},    {"Wheel", false},   {"Pressure", false},  {"Note", true},
    {"Macro 1", false},  {"Macro 2", false}, {"Macro 3", false}, {"Macro 4", false},   {"Macro 5", false},
    {"Macro 6", false},  {"Macro 7", false}, {"Macro 8", false},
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
static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::triggerSource) && !modDestFor(ParamId::ceiling));
static_assert(modDestInfo(*modDestFor(ParamId::filterHz)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::filterHz)).reach == 5.0);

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
    default:
        return std::clamp(moved, static_cast<double>(s.min), static_cast<double>(s.max));
    }
}

inline double applyMod(ModDest dest, double base, double sum) noexcept HBA_NONBLOCKING {
    const auto& info = modDestInfo(dest);
    if (sum == 0.0) {
        const auto& s = spec(info.param);
        return std::clamp(base, static_cast<double>(s.min), static_cast<double>(s.max));
    }
    return fromModDomain(info, modDomain(info, base), sum);
}

struct ModRoute {
    ModSource source = ModSource::off;
    ModDest dest{};
    float amount = 0.0f;
    MapCurve map{};

    constexpr bool active() const noexcept { return source != ModSource::off && amount != 0.0f; }
    bool operator==(const ModRoute&) const = default;
};

using ModRoutes = std::array<ModRoute, kModSlotCount>;
using MacroNames = std::array<std::string, kMacroCount>;

struct ModValues {
    std::array<double, kModSourceCount> values{};

    double& operator[](ModSource s) noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(s)]; }
    double operator[](ModSource s) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(s)]; }
};

struct ModSums {
    std::array<double, kModDestCount> values{};

    void clear() noexcept HBA_NONBLOCKING { values.fill(0.0); }
    double& operator[](ModDest d) noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(d)]; }
    double operator[](ModDest d) const noexcept HBA_NONBLOCKING { return values[static_cast<std::size_t>(d)]; }

    double read(ParamId id, double base) const noexcept HBA_NONBLOCKING {
        const auto d = modDestFor(id);
        return d ? applyMod(*d, base, values[static_cast<std::size_t>(*d)]) : base;
    }
};

inline void sumModRoutes(const ModRoutes& routes, const ModValues& sources, ModSums& out) noexcept HBA_NONBLOCKING {
    out.clear();
    for (const auto& route : routes) {
        if (!route.active() || static_cast<std::size_t>(route.dest) >= kModDestCount)
            continue;
        const double raw = sources[route.source];
        const bool bipolar = modSourceInfo(route.source).bipolar;
        const double mapped = hba::dsp::mapSource(route.map, raw, bipolar);
        out[route.dest] += mapped * static_cast<double>(route.amount);
    }
}

ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames() noexcept;

} // namespace cd
