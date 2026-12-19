// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Vitrelith's 48-slot via-scaled modulation matrix, 4 Motion modulators, and 4 Free EG gesture lanes.
#pragma once

#include "vt/params.h"

#include <hba/core/matrix.h>
#include <hba/core/modulation.h>
#include <hba/core/motion.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vt {

enum class ModSource : std::uint8_t {
    off,
    mod1,
    mod2,
    mod3,
    mod4,
    free1,    // Free EG Gesture Lane 1 (X / Strike Pos, -1..1)
    free2,    // Free EG Gesture Lane 2 (Y / Force-Bite, -1..1)
    free3,    // Free EG Gesture Lane 3 (Morph Gesture, -1..1)
    free4,    // Free EG Gesture Lane 4 (Formant Gesture, -1..1)
    morph,    // 1-Gesture Performance Morph Axis (0..1)
    modEnv,   // Mod Envelope (0..1)
    ampEnv,   // Amp Envelope (0..1)
    key,      // Note pitch from middle C / 48 (-1..1)
    vel,      // Note velocity (0..1)
    bend,     // Pitch bend (-1..1)
    wheel,    // Mod wheel CC1 (0..1)
    slide,    // CC74 / MPE slide (-1..1)
    pressure, // Aftertouch / MPE pressure (0..1)
    voiceRnd, // Per-voice deterministic spread (-1..1)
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
inline constexpr int kModSlotCount = 48;

constexpr ModSource modulatorSource(int mod) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::mod1) + std::clamp(mod, 0, kModCount - 1));
}
constexpr ModSource freeEgSource(int lane) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::free1) + std::clamp(lane, 0, kFreeEgCount - 1));
}
constexpr ModSource macroSource(int macro) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}

struct ModSourceInfo {
    std::string_view name;
    std::string_view tag;
    bool bipolar = false;
};

inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},      {"Mod 1", "M1", true},      {"Mod 2", "M2", true},      {"Mod 3", "M3", true},
    {"Mod 4", "M4", true},   {"Free 1", "F1", true},     {"Free 2", "F2", true},     {"Free 3", "F3", true},
    {"Free 4", "F4", true},  {"Morph", "Mrp", false},    {"Mod Env", "MEnv", false}, {"Amp Env", "AEnv", false},
    {"Key", "Key", true},    {"Velocity", "Vel", false}, {"Bend", "Bnd", true},      {"Wheel", "Whl", false},
    {"Slide", "Sld", true},  {"Pressure", "AT", false},  {"Voice Rnd", "Rnd", true}, {"Macro 1", "1", false},
    {"Macro 2", "2", false}, {"Macro 3", "3", false},    {"Macro 4", "4", false},    {"Macro 5", "5", false},
    {"Macro 6", "6", false}, {"Macro 7", "7", false},    {"Macro 8", "8", false},
}};

constexpr const ModSourceInfo& modSourceInfo(ModSource source) noexcept {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1u)];
}

using Matrix = hba::core::ModMatrix<ParamId, ModSource, kParams, kModSources, kModSlotCount>;
using ModDest = Matrix::Dest;
using ModRoute = Matrix::Route;
using ModRoutes = Matrix::Routes;
using ModSends = Matrix::Sends;
using ModSourceValues = Matrix::SourceValues;
using ModSums = Matrix::Sums;
using MacroNames = std::array<std::string, kMacroCount>;

struct MotionTraits {
    using Matrix = vt::Matrix;
    static constexpr int count = kModCount;
    static constexpr const auto& rates = kModRateQuarters;
    using Field = ModField;
    static constexpr ParamId scale = ParamId::motion;
    static constexpr ModSource source(int mod) noexcept { return modulatorSource(mod); }
};

using ModCurves = hba::core::ModCurves<MotionTraits>;
using ModConfigs = hba::core::ModConfigs<MotionTraits>;
using FreeCurves = std::array<hba::dsp::Curve, kFreeEgCount>;

inline ModCurves defaultModCurves() {
    ModCurves curves{};
    for (auto& c : curves) {
        c.count = 2;
        c.points[0] = {0.0f, 1.0f, 0.0f, hba::dsp::Segment::smooth};
        c.points[1] = {0.5f, -1.0f, 0.0f, hba::dsp::Segment::smooth};
    }
    return curves;
}

inline FreeCurves defaultFreeCurves() {
    FreeCurves curves{};
    // Lane 1 (X / Strike Pos): gentle arc across string node to antinode
    curves[0].count = 3;
    curves[0].points[0] = {0.0f, -0.45f, 0.0f, hba::dsp::Segment::smooth};
    curves[0].points[1] = {0.42f, 0.65f, 0.0f, hba::dsp::Segment::smooth};
    curves[0].points[2] = {0.82f, -0.25f, 0.0f, hba::dsp::Segment::smooth};
    // Lane 2 (Y / Force / VPM Bite): crisp percussive swell and settle
    curves[1].count = 3;
    curves[1].points[0] = {0.0f, 0.85f, -0.3f, hba::dsp::Segment::smooth};
    curves[1].points[1] = {0.28f, -0.20f, 0.2f, hba::dsp::Segment::smooth};
    curves[1].points[2] = {0.72f, 0.35f, 0.0f, hba::dsp::Segment::smooth};
    // Lane 3 (Morph Gesture): slow rising physical transformation
    curves[2].count = 3;
    curves[2].points[0] = {0.0f, -0.60f, 0.0f, hba::dsp::Segment::smooth};
    curves[2].points[1] = {0.55f, 0.80f, 0.0f, hba::dsp::Segment::smooth};
    curves[2].points[2] = {0.90f, 0.15f, 0.0f, hba::dsp::Segment::smooth};
    // Lane 4 (Formant Gesture): expressive vowel sweep
    curves[3].count = 4;
    curves[3].points[0] = {0.0f, -0.50f, 0.0f, hba::dsp::Segment::smooth};
    curves[3].points[1] = {0.30f, 0.50f, 0.0f, hba::dsp::Segment::smooth};
    curves[3].points[2] = {0.65f, -0.35f, 0.0f, hba::dsp::Segment::smooth};
    curves[3].points[3] = {0.92f, 0.40f, 0.0f, hba::dsp::Segment::smooth};
    return curves;
}

inline MacroNames defaultMacroNames() {
    return {"Bright", "Morph", "Bite", "Stiff", "Body", "Formant", "Decay", "Chamber"};
}

std::optional<ModSource> findModSource(std::string_view name);
std::optional<ModDest> findModDest(std::string_view key);

} // namespace vt
