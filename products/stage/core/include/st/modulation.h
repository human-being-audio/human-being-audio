// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Stage's modulation matrix on the studio's shared one (hba/core/matrix.h): its sources (the four Motion modulators,
// what the ear hears of the track's sound, the played note and its velocity, the bend, the mod wheel, slide and
// pressure, and the eight macros), the destinations derived from the parameter table, and the routes, each of which
// another source may scale (hba/core/modulation.h: `via`).
//
// The eight scene controls are the destinations that matter: whatever moves them moves the picture.
#pragma once

#include "st/params.h"

#include <hba/core/matrix.h>
#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace st {

enum class ModSource : std::uint8_t {
    off,
    mod1, // the Motion modulators: their shape times their depth times Motion, -1..1
    mod2,
    mod3,
    mod4,
    level, // the track's loudness, 0..1 (st/heard.h, as are the seven after it)
    low,
    mid,
    high,
    onset,    // 1 at an attack in the sound, then falling
    bright,   // the spectral centroid, 0..1
    noise,    // the spectral flatness, 0..1
    pitch,    // the pitch heard (glided, held through silence), in semitones from middle C over 48: -1..1
    key,      // the last note played (glided), in semitones from middle C over 48: -1..1, 0 before any note
    velocity, // the last note's velocity, 0..1
    bend,     // the pitch wheel, -1..1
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

inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},      {"Mod 1", "M1", true},   {"Mod 2", "M2", true},      {"Mod 3", "M3", true},
    {"Mod 4", "M4", true},   {"Level", "Lvl", false}, {"Low", "Low", false},      {"Mid", "Mid", false},
    {"High", "High", false}, {"Onset", "Hit", false}, {"Bright", "Brt", false},   {"Noise", "Nse", false},
    {"Pitch", "Pch", true},  {"Key", "Key", true},    {"Velocity", "Vel", false}, {"Bend", "Bnd", true},
    {"Wheel", "Whl", false}, {"Slide", "Sld", true},  {"Pressure", "AT", false},  {"Macro 1", "1", false},
    {"Macro 2", "2", false}, {"Macro 3", "3", false}, {"Macro 4", "4", false},    {"Macro 5", "5", false},
    {"Macro 6", "6", false}, {"Macro 7", "7", false}, {"Macro 8", "8", false},
}};

constexpr const ModSourceInfo& modSourceInfo(ModSource source) noexcept {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1)];
}
std::optional<ModSource> findModSource(std::string_view name);

// The matrix: the destinations are every continuous parameter the table does not keep out of reach, in table
// order.
inline constexpr int kModSlotCount = 32;
using Matrix = hba::core::ModMatrix<ParamId, ModSource, kParams, kModSources, kModSlotCount>;
using ModDest = Matrix::Dest;
using ModDestInfo = Matrix::DestInfo;
inline constexpr int kModDestCount = Matrix::kDestCount;
inline constexpr auto& kModDests = Matrix::kDests;
static_assert(kModDestCount < 256, "ModDest is a byte");

constexpr const ModDestInfo& modDestInfo(ModDest dest) noexcept { return Matrix::destInfo(dest); }
constexpr std::optional<ModDest> modDestFor(ParamId id) noexcept { return Matrix::destFor(id); }

static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::glide));
static_assert(modDestFor(knobParam(0)) && modDestFor(knobParam(7)) &&
                  modDestInfo(*modDestFor(ParamId::knob1)).reach == 1.0,
              "a full route moves a scene control across its whole travel");
static_assert(modDestInfo(*modDestFor(ParamId::fall)).scale == ModScale::octaves &&
              modDestInfo(*modDestFor(ParamId::mod1Speed)).scale == ModScale::octaves);

using ModRoute = Matrix::Route;
using ModRoutes = Matrix::Routes;
using MacroNames = std::array<std::string, kMacroCount>;
using ModSourceValues = Matrix::SourceValues;

// The note Key and Pitch read as 0, and the span they read over: middle C (MIDI 60) and four octaves each way, which
// covers a piano's playing range, so a melody uses most of a routed control's travel.
inline constexpr double kKeyRootMidi = 60.0;
inline constexpr double kKeySpanSemitones = 48.0;
constexpr double keySourceValue(double note) noexcept {
    return std::clamp((note - kKeyRootMidi) / kKeySpanSemitones, -1.0, 1.0);
}

// A route from `source` to `param` (which must be a destination), scaled by `via` when there is one.
ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map = {},
                   ModSource via = ModSource::off) noexcept;

ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames();

// Every destination's route sum for `sources`, each route's send in `sends`.
inline Matrix::Sums modSums(const ModRoutes& routes, const ModSourceValues& sources,
                            Matrix::Sends& sends) noexcept HBA_NONBLOCKING {
    return Matrix::sums(routes, sources, sends);
}
inline Matrix::Sums modSums(const ModRoutes& routes, const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    return Matrix::sums(routes, sources);
}

// Sources at rest: no sound and no MIDI (the modulators, the ear and the note at 0), the macros where they are set.
// Where a handle's ring sits.
ModSourceValues restingSources(const Params& params) noexcept;
// The same with the sources the engine holds (`held`'s pitch, key, velocity, bend, wheel, slide and pressure stay where
// they were left), which is what plays when the sound comes back.
ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept;
inline constexpr std::array<ModSource, 7> kHeldSources{ModSource::pitch,   ModSource::key,   ModSource::velocity,
                                                       ModSource::bend,    ModSource::wheel, ModSource::slide,
                                                       ModSource::pressure};

} // namespace st
