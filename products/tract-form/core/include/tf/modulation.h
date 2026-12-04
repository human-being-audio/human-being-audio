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

// The destinations: every continuous parameter the table does not keep out of reach, in table order. A route at
// amount 1 and a source at 1 moves `param` by `reach`, in octaves when `scale` is octaves (degrees, wrapping round,
// when it is wrap), otherwise in its own units: the studio's matrix (hba/core/modulation.h), read from kParams.
using hba::core::modScaleOf;
enum class ModDest : std::uint8_t {};
using ModDestInfo = hba::core::ModDestInfo<ParamId>;
inline constexpr int kModDestCount = hba::core::countModDests(kParams);
inline constexpr auto kModDests = hba::core::makeModDests<kModDestCount, ParamId>(kParams);
inline constexpr auto kModDestIndex = hba::core::makeModDestIndex(kParams);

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

// A destination's base in the domain routes add in (log2 of it for octaves, otherwise itself), where the engine
// smooths it; that base moved by the routes' sum, in range except that a wrapping one is not wrapped (the engine
// plays the unwrapped phase so it never jumps); and a moved value as a parameter shows it.
using hba::core::applyModulation;
using hba::core::displayValue;
using hba::core::fromModDomain;
using hba::core::modDomain;

// One slot of the matrix. A slot whose source is Off does nothing. Its map bends the source before the amount
// scales it (see MapCurve): empty, as every route starts, reads the source as it is.
using ModRoute = hba::core::ModRoute<ModSource, ModDest>;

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
    return hba::core::routeSend(route, sources, kModSources);
}

// Every destination's route sum for `sources`, and each route's send in `sends`.
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes, const ModSourceValues& sources,
                                                 std::array<float, kModSlotCount>& sends) noexcept HBA_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources, sends);
}

// Every destination's route sum for `sources`.
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes,
                                                 const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources);
}

// The parameters as the routes move them for `sources`, every destination in range and wrapping ones
// shown wrapped: what a knob's modulation ring shows, and what the engine plays without its smoothing.
inline Params modulated(const Params& params, const ModRoutes& routes, const ModSourceValues& sources) noexcept {
    return hba::core::modulatedParams(params, kModDests, modSums(routes, sources));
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
