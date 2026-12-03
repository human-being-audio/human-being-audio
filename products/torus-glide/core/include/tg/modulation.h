// SPDX-License-Identifier: AGPL-3.0-or-later
// Torus Glide's modulation matrix on the studio's shared one (hba/core/modulation.h): its sources (the four
// Motion modulators, the amplitude envelope, the played note's velocity, pitch and random level, the mod wheel,
// pressure and slide, the XY pad and the eight macros), the destinations derived from the parameter table, and
// 32 routes. The engine that applies a route and the editor that draws it read this one definition.
//
// Torus Glide plays one note at a time (its five voices are one chord), so every source has one value. The
// matrix is read once per 32-sample control tick (every destination is ModTiming::block), with each route's
// response map evaluated exactly (hba::dsp::mapSource).
#pragma once

#include "tg/params.h"

#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tg {

enum class ModSource : std::uint8_t {
    off,
    mod1, // the Motion modulators: their shape times their depth, -1..1
    mod2,
    mod3,
    mod4,
    ampEnv,   // the amplitude envelope's shape, 0..1 (the note's velocity left out)
    velocity, // the note's velocity, 0..1
    note,     // the note's pitch: 0 at MIDI 36, -1 at MIDI 0, 1 at MIDI 72 and above
    wheel,    // CC1
    pressure, // channel or polyphonic aftertouch
    slide,    // CC74 (MPE timbre): 0 at 64, -1..1
    random,   // one level per note (each note that opens the gate), -1..1
    padX,     // the XY pad's position (as its parameters hold it, touched or not), 0..1
    padY,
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
    {"Off", "", false},       {"Mod 1", "M1", true},     {"Mod 2", "M2", true},      {"Mod 3", "M3", true},
    {"Mod 4", "M4", true},    {"Amp Env", "Env", false}, {"Velocity", "Vel", false}, {"Note", "Key", true},
    {"Wheel", "Whl", false},  {"Pressure", "AT", false}, {"Slide", "Sld", true},     {"Random", "Rnd", true},
    {"Pad X", "PadX", false}, {"Pad Y", "PadY", false},  {"Macro 1", "1", false},    {"Macro 2", "2", false},
    {"Macro 3", "3", false},  {"Macro 4", "4", false},   {"Macro 5", "5", false},    {"Macro 6", "6", false},
    {"Macro 7", "7", false},  {"Macro 8", "8", false},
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

static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::mode) && !modDestFor(ParamId::padX) &&
                  !modDestFor(ParamId::phaseOffset) && !modDestFor(ParamId::quality) && !modDestFor(ParamId::mod1Rate),
              "macros, choices, the pad's position and the loop's phase are not destinations");
static_assert(modDestInfo(*modDestFor(ParamId::filterHz)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::filterHz)).reach == 3.0);
static_assert(modDestInfo(*modDestFor(ParamId::bellCenter)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::bellCenter)).reach == 2.0);
static_assert(modDestInfo(*modDestFor(ParamId::mod1Phase)).scale == ModScale::wrap &&
              modDestInfo(*modDestFor(ParamId::mod1Speed)).scale == ModScale::octaves);

using ModRoute = hba::core::ModRoute<ModSource, ModDest>;
// Thirty-two slots: a factory preset's own routes and its macros take up to 28, leaving the player at least 4.
inline constexpr int kModSlotCount = 32;
using ModRoutes = std::array<ModRoute, kModSlotCount>;
using MacroNames = std::array<std::string, kMacroCount>;
// The current value of every source, -1..1 or 0..1 (see kModSources).
using ModSourceValues = std::array<double, kModSourceCount>;

// The Note source for a MIDI note: 0 at 36, -1 at 0, 1 at 72 and above.
constexpr double noteSourceValue(double note) noexcept { return std::clamp((note - 36.0) / 36.0, -1.0, 1.0); }

// A route from `source` to `param` (which must be a destination).
ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map = {}) noexcept;
// The response that reads a bipolar source (a modulator) as 0..1: its lowest point sends nothing, its highest the
// whole amount. What the old lanes did for Morph and the Risset gate.
hba::dsp::MapCurve unipolarMap() noexcept;

// What a new Torus Glide starts with: Mod 1 morphing through the scenes and Mod 2 on the filter (the lanes it always
// had), the mod wheel on Morph, Slide on the filter (one octave each way), Pressure on Drive, and eight macros.
ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames();
// The routes from the mod wheel, Slide and Pressure every factory preset carries: what those controls used to do
// out of sight, now in the matrix.
inline constexpr float kWheelMorphAmount = 1.0f;
inline constexpr float kSlideFilterAmount = 1.0f / 3.0f; // one octave each way (reach 3 octaves)
inline constexpr float kPressureDriveAmount = 0.5f;      // +25% drive at full pressure (reach 0.5)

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
// `params` with every destination moved by `sums`, as the engine plays it (kept in range; a wrapping one
// unwrapped).
inline Params applySums(const Params& params, const std::array<double, kModDestCount>& sums) noexcept HBA_NONBLOCKING {
    Params out = params;
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        out[info.param] =
            static_cast<float>(hba::core::applyModulation(info, static_cast<double>(params[info.param]), sums[d]));
    }
    return out;
}
// The same, not yet held to the ranges: what the engine hands the pad's world (tg/pad.h) before it clamps once
// (clampDestinations), so a route and the pad that push past a range and back again play what they add up to.
inline Params applySumsUnclamped(const Params& params,
                                 const std::array<double, kModDestCount>& sums) noexcept HBA_NONBLOCKING {
    Params out = params;
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        if (sums[d] == 0.0)
            continue;
        const auto& info = kModDests[d];
        const double base = std::clamp(static_cast<double>(params[info.param]), info.min, info.max);
        const double moved = info.scale == ModScale::octaves ? std::exp2(std::log2(base) + info.reach * sums[d])
                                                             : base + info.reach * sums[d];
        out[info.param] = static_cast<float>(moved);
    }
    return out;
}
// Every destination held to its range (a wrapping one left unwrapped: the engine plays the unwrapped phase).
inline void clampDestinations(Params& played) noexcept HBA_NONBLOCKING {
    for (const auto& info : kModDests)
        if (info.scale != ModScale::wrap)
            played[info.param] =
                static_cast<float>(std::clamp(static_cast<double>(played[info.param]), info.min, info.max));
}
// Every destination as the engine plays it: the routes' sums (`sums`) and then, held to the ranges, Morph's one
// exception. In Möbius Morph is an offset round the torus, not a place between scenes, so it is not held to 0..1: a
// route past 1 keeps turning and one below 0 turns back. With Auto-Morph the torus turns with the loop and only the
// sources that are not the Motion modulators offset it (a modulator's own cycle, a ramp's reset most of all, would
// jump the turn a whole octave); without it every route and the pad's Copedent world do. `beforeClamp` is Morph as
// played after the pad's world, before clampDestinations (tg/pad.h); `sources` the values the routes read.
inline double mobiusMorph(const Params& params, const ModRoutes& routes, const ModSourceValues& sources,
                          double beforeClamp) noexcept HBA_NONBLOCKING {
    if (!params.flag(ParamId::morphAuto))
        return beforeClamp;
    const auto dest = *modDestFor(ParamId::morph);
    double sum = 0.0;
    for (const auto& route : routes)
        if (route.active() && route.dest == dest && (route.source < ModSource::mod1 || route.source > ModSource::mod4))
            sum += routeSend(route, sources);
    const auto& info = modDestInfo(dest);
    return std::clamp(static_cast<double>(params[ParamId::morph]), info.min, info.max) + info.reach * sum;
}

// The parameters as the routes move them for `sources`, wrapping destinations shown wrapped: what a control's
// modulation ring shows.
inline Params modulated(const Params& params, const ModRoutes& routes, const ModSourceValues& sources) noexcept {
    return hba::core::modulatedParams(params, kModDests, modSums(routes, sources));
}

// The velocity of every note Torus Glide plays for itself: the audition, the WAV bounce, the dragged MIDI file and the
// editor's pictures at rest. One value, so what is dragged out is what the pictures show.
inline constexpr float kShownVelocity = 0.95f;

// The Random source's level for the `count`-th note that opened the gate (1 for the first): what the engine draws.
constexpr double noteRandomLevel(std::uint32_t count) noexcept {
    return static_cast<double>(hba::dsp::laneHash(count * 0x9e3779b9U + 0x7f4a7c15U)) / 2147483647.5 - 1.0;
}

// Sources at rest: a note at `velocity` and `note` just struck (the envelope and the modulators at 0, no wheel,
// pressure or slide, Random 0), the pad where its parameters hold it, the macros where they are set.
ModSourceValues restingSources(const Params& params, double velocity = kShownVelocity, int note = 41) noexcept;

} // namespace tg
