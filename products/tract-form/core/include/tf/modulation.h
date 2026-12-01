// The modulation matrix: sources, destinations and routes. Every continuous parameter is a destination,
// and how far a route moves it comes from the parameter table, so the engine that applies a route and
// the interface that draws it read one definition.
#pragma once

#include "tf/curve.h"
#include "tf/params.h"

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

// A destination's scale, resolved: never `automatic`.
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

// A destination: an index into the parameters a route can reach, in table order.
enum class ModDest : std::uint8_t {};

// What a destination moves and how far: a route at amount 1 and a source at 1 moves `param` by `reach`, in
// octaves when `scale` is octaves (degrees, wrapping round, when it is wrap), otherwise in its own units.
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
// The destination that moves a parameter, if routes can reach it.
constexpr std::optional<ModDest> modDestFor(ParamId id) {
    const int index = kModDestIndex[std::min(static_cast<std::size_t>(id), kModDestIndex.size() - 1)];
    if (id >= ParamId::count || index < 0)
        return std::nullopt;
    return static_cast<ModDest>(index);
}

static_assert(kModDestCount < 256, "ModDest is a byte");
static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::mod1Hz) && !modDestFor(ParamId::foldType));
static_assert(modDestInfo(*modDestFor(ParamId::reach)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::reach)).reach == 2.0);
static_assert(modDestInfo(*modDestFor(ParamId::morph)).reach == 0.5 &&
              modDestInfo(*modDestFor(ParamId::fit)).scale == ModScale::wrap &&
              modDestInfo(*modDestFor(ParamId::fit)).reach == 180.0);

// A destination's base value (in range) in the domain routes add in: log2 of it for octaves, otherwise
// itself. The engine smooths it there.
inline double modDomain(const ModDestInfo& info, double base) noexcept HBA_NONBLOCKING {
    const auto& s = spec(info.param);
    const double value = std::clamp(base, static_cast<double>(s.min), static_cast<double>(s.max));
    return info.scale == ModScale::octaves ? std::log2(value) : value;
}

// A destination's value from its base in that domain moved by `sum` (the routes' amounts times their
// sources), in the parameter's units. Kept in range, except that a wrapping one is not wrapped: the engine
// plays the unwrapped phase so it never jumps (see displayValue).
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
    return fromModDomain(info, modDomain(info, base), sum);
}

// A moved value as a parameter shows it: wrapping destinations back into their range.
inline double displayValue(const ModDestInfo& info, double value) noexcept HBA_NONBLOCKING {
    if (info.scale != ModScale::wrap)
        return value;
    const auto& s = spec(info.param);
    const double range = static_cast<double>(s.max) - static_cast<double>(s.min);
    return s.min + (value - s.min) - range * std::floor((value - s.min) / range);
}

// One slot of the matrix. A slot whose source is Off does nothing.
struct ModRoute {
    ModSource source = ModSource::off;
    ModDest dest{};
    float amount = 0.0f; // -1..1
    // How the route bends its source before the amount scales it (see MapCurve): empty, as every route
    // starts, reads the source as it is.
    MapCurve map{};

    constexpr bool active() const { return source != ModSource::off && source < ModSource::count && amount != 0.0f; }
    bool operator==(const ModRoute&) const = default;
};

// Thirty-two slots: the default patch's expression wiring and its lanes take twelve, and every factory
// preset routes its eight macros on top, with room left for the player.
inline constexpr int kModSlotCount = 32;
using ModRoutes = std::array<ModRoute, kModSlotCount>;

// The macros' names, the user's or the preset's. An empty one names itself after what it moves.
using MacroNames = std::array<std::string, kMacroCount>;

// The current value of every source, -1..1 or 0..1 (see ModSourceInfo).
using ModSourceValues = std::array<double, kModSourceCount>;

// What the modulation is doing, for the interface: the engine fills it every control period.
struct ModulationState {
    std::array<float, kModCount> modValue{};     // each modulator's send, -1..1, after its depth and Motion
    std::array<float, kModCount> modPhase{};     // 0..1
    // Each modulator's time as it played this period, with what the routes did to its speed, swing, phase
    // and sustain: hba::dsp::laneTimePhase(modTime[m], clock) at the clock in modClock[m] is modPhase[m]
    // (for an Envelope while its note is held: after the release it also depends on when the note let go).
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    // The clock each modulator reads, before swing: quarter notes for the tempo modes (the host position for
    // Sync, the note's for Retrig and Envelope) and seconds for the free ones (the free-running clock for
    // Free, the note's for Free R).
    std::array<double, kModCount> modClock{};
    std::array<float, kModSourceCount> source{}; // every source's value
    std::array<float, kModSlotCount> route{};    // each route's send now (routeSend)
    // Every parameter as played: smoothed, routes applied, degrees wrapped into range.
    std::array<float, kParamCount> effective{};
};

static_assert(std::is_trivially_copyable_v<ModulationState>, "the engine hands it to the interface by copy");

// What a route sends its destination for `sources`: its source through its map, times its amount. Zero
// when the route is inactive. With an empty map, exactly the source times the amount.
inline double routeSend(const ModRoute& route, const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    if (!route.active())
        return 0.0;
    const auto source = static_cast<std::size_t>(route.source);
    return hba::dsp::mapSource(route.map, sources[source], kModSources[source].bipolar) *
           static_cast<double>(route.amount);
}

// Every destination's route sum for `sources`, and each route's send in `sends`.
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

// Every destination's route sum for `sources`.
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes,
                                                 const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    std::array<float, kModSlotCount> sends{};
    return modSums(routes, sources, sends);
}

// The parameters as the routes move them for `sources`, every destination in range and wrapping ones
// shown wrapped: what a knob's modulation ring shows, and what the engine plays without its smoothing.
inline Params modulated(const Params& params, const ModRoutes& routes, const ModSourceValues& sources) noexcept {
    Params out = params;
    const auto sum = modSums(routes, sources);
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        out[info.param] = static_cast<float>(displayValue(info, applyModulation(info, params[info.param], sum[d])));
    }
    return out;
}

// The Note source for a pitch in MIDI notes: 0 at 36, -1 at 0, 1 at 72 and above.
inline double noteSourceValue(double note) noexcept HBA_NONBLOCKING {
    return std::clamp((note - 36.0) / 36.0, -1.0, 1.0);
}

// Sources as they sit before anything moves: a note at `velocity` and `note`, controllers at rest (slide at
// its centre), modulators and Random at zero, the macros where `params` has them.
inline ModSourceValues restingSources(const Params& params, double velocity = 1.0, int note = 36) noexcept {
    ModSourceValues s{};
    s[static_cast<std::size_t>(ModSource::velocity)] = std::clamp(velocity, 0.0, 1.0);
    s[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(note);
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = params[macroParam(k)];
    return s;
}

// The default patch's routes (Coupled Reese): the modulators on the 1.x lanes' targets (Mod 1 turns the
// voices' phases opposite ways), the expression 1.x wired in (velocity, wheel, pressure, slide), and the
// eight macros. Each factory preset has its own eight (tools/assign_macros.py).
ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames() noexcept;

} // namespace tf
