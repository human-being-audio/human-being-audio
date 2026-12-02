// SPDX-License-Identifier: AGPL-3.0-or-later
// Pole Field's modulation matrix on the studio's shared one (hba/core/modulation.h): its sources (the four Motion
// modulators, the envelope follower, the played note and the bend, the mod wheel, slide and pressure, and the eight
// macros), the destinations derived from the parameter table, and 32 routes. The engine that applies a route and
// the editor that draws it read this one definition.
//
// Pole Field is an effect that MIDI can play: the note it last heard tracks the poles (Key), the bend moves them
// (Bend), and the wheel, slide and pressure move the morph and the drive, each through a route the matrix shows. The
// matrix is read once per 8-sample control tick (every destination is ModTiming::block), with each route's
// response map evaluated exactly (hba::dsp::mapSource).
#pragma once

#include "pf/params.h"

#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace pf {

enum class ModSource : std::uint8_t {
    off,
    mod1, // the Motion modulators: their shape times their depth times Motion, -1..1
    mod2,
    mod3,
    mod4,
    env,      // the envelope follower, 0..1
    key,      // the last note played (glided), in semitones from F1 over 96: -1..1, 0 before any note
    bend,     // the pitch bend in semitones over 96 (the bend range the host sets, RPN 0), -1..1
    wheel,    // CC1, 0..1
    slide,    // CC74 (MPE timbre): 0 at 64, -1..1
    pressure, // channel or polyphonic aftertouch, 0..1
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
    {"Off", "", false},      {"Mod 1", "M1", true},   {"Mod 2", "M2", true},     {"Mod 3", "M3", true},
    {"Mod 4", "M4", true},   {"Env", "Env", false},   {"Key", "Key", true},      {"Bend", "Bnd", true},
    {"Wheel", "Whl", false}, {"Slide", "Sld", true},  {"Pressure", "AT", false}, {"Macro 1", "1", false},
    {"Macro 2", "2", false}, {"Macro 3", "3", false}, {"Macro 4", "4", false},   {"Macro 5", "5", false},
    {"Macro 6", "6", false}, {"Macro 7", "7", false}, {"Macro 8", "8", false},
}};

constexpr const ModSourceInfo& modSourceInfo(ModSource source) noexcept {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1)];
}
std::optional<ModSource> findModSource(std::string_view name);

// The destinations: every continuous parameter the table does not keep out of reach, in table order.
enum class ModDest : std::uint8_t {};
using ModDestInfo = hba::core::ModDestInfo<ParamId>;
inline constexpr int kModDestCount = hba::core::countModDests(kParams);
// Freq plays past its set range, to +-kFreqPlayedLimit, so Key tracks the whole keyboard.
inline constexpr auto kModDests = [] {
    auto dests = hba::core::makeModDests<kModDestCount, ParamId>(kParams);
    for (auto& info : dests)
        if (info.param == ParamId::freq) {
            info.min = -static_cast<double>(kFreqPlayedLimit);
            info.max = static_cast<double>(kFreqPlayedLimit);
        }
    return dests;
}();
inline constexpr auto kModDestIndex = hba::core::makeModDestIndex(kParams);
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

static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::cube) && !modDestFor(ParamId::glide) &&
                  !modDestFor(ParamId::quality) && !modDestFor(ParamId::mod1Rate) && !modDestFor(ParamId::subLock),
              "macros, choices, toggles and the glide are not destinations");
static_assert(modDestInfo(*modDestFor(ParamId::freq)).scale == ModScale::linear &&
              modDestInfo(*modDestFor(ParamId::freq)).reach == static_cast<double>(kFreqReach));
static_assert(modDestInfo(*modDestFor(ParamId::morphX)).reach == 0.5 &&
              modDestInfo(*modDestFor(ParamId::transform)).reach == 1.0);
static_assert(modDestInfo(*modDestFor(ParamId::fit)).scale == ModScale::wrap &&
              modDestInfo(*modDestFor(ParamId::fit)).reach == 180.0);
static_assert(modDestInfo(*modDestFor(ParamId::subSplit)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::envAttack)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::mod1Speed)).scale == ModScale::octaves);

using ModRoute = hba::core::ModRoute<ModSource, ModDest>;
// Thirty-two slots: a factory preset's own routes, its expression and its macros take at most 28, leaving the
// player at least 4.
inline constexpr int kModSlotCount = 32;
using ModRoutes = std::array<ModRoute, kModSlotCount>;
using MacroNames = std::array<std::string, kMacroCount>;
// The current value of every source, -1..1 or 0..1 (see kModSources).
using ModSourceValues = std::array<double, kModSourceCount>;

// The note Key reads as 0, and the span it reads over: F1 (MIDI 29, 43.65 Hz) and 96 semitones (to MIDI 125), so a
// Key route to Freq at +100% moves the poles one semitone per semitone played.
inline constexpr double kKeyRootMidi = 29.0;
inline constexpr double kKeySpanSemitones = 96.0;
constexpr double keySourceValue(double note) noexcept {
    return std::clamp((note - kKeyRootMidi) / kKeySpanSemitones, -1.0, 1.0);
}
constexpr double bendSourceValue(double semitones) noexcept {
    return std::clamp(semitones / kKeySpanSemitones, -1.0, 1.0);
}
static_assert(kKeySpanSemitones == static_cast<double>(kFreqReach), "Key and Bend track Freq exactly at +100%");

// A route from `source` to `param` (which must be a destination).
ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map = {}) noexcept;

// What the MIDI controls have always done, now as routes every preset carries (and a new Pole Field starts with):
// the wheel opens Morph Y, slide moves Morph X both ways, pressure pushes Morph Z and the drive, and the bend moves
// every pole by the bent semitones. Pitch tracking is a Key route to Freq at +100%.
inline constexpr float kWheelMorphYAmount = 0.9f;    // +45% of Morph Y at full wheel (reach 0.5)
inline constexpr float kSlideMorphXAmount = 0.9f;    // +-45% of Morph X (reach 0.5)
inline constexpr float kPressureMorphZAmount = 0.8f; // +40% of Morph Z
inline constexpr float kPressureDriveAmount = 0.5f;  // +25% of Drive
inline constexpr float kBendFreqAmount = 1.0f;       // the bent semitones
inline constexpr float kKeyFreqAmount = 1.0f;        // the played semitones from F1

// What a new Pole Field starts with: Mod 1 and Mod 2 on Morph X and Y, the expression routes above, and eight
// macros (defaultMacroNames).
ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames();

// What a route sends its destination for `sources`: its source through its map, times its amount.
inline double routeSend(const ModRoute& route, const ModSourceValues& sources) noexcept PF_NONBLOCKING {
    return hba::core::routeSend(route, sources, kModSources);
}
// Every destination's route sum for `sources`, each route's send in `sends`.
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes, const ModSourceValues& sources,
                                                 std::array<float, kModSlotCount>& sends) noexcept PF_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources, sends);
}
inline std::array<double, kModDestCount> modSums(const ModRoutes& routes,
                                                 const ModSourceValues& sources) noexcept PF_NONBLOCKING {
    return hba::core::modSums<kModDestCount>(routes, sources, kModSources);
}
// `params` with every destination moved by `sums`, as the engine plays it (kept in range; a wrapping one left
// unwrapped, which the engine plays without a jump).
inline Params applySums(const Params& params, const std::array<double, kModDestCount>& sums) noexcept PF_NONBLOCKING {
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

// Sources at rest: no audio and no MIDI (the modulators and the follower at 0, no note, bend, wheel, slide or
// pressure), the macros where they are set. Where a handle's ring sits.
ModSourceValues restingSources(const Params& params) noexcept;
// The same with the MIDI sources the engine holds (`held`'s key, bend, wheel, slide and pressure: the last note, the
// bend and the controllers stay where they were left), which is what plays when the audio comes back.
ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept;
inline constexpr std::array<ModSource, 5> kHeldMidiSources{ModSource::key, ModSource::bend, ModSource::wheel,
                                                           ModSource::slide, ModSource::pressure};

} // namespace pf
