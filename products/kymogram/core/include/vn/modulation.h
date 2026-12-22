// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kymogram's sources and its 32-slot matrix, on hba::core::ModMatrix and the shared Motion runner.
#pragma once

#include "vn/params.h"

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

namespace vn {

enum class ModSource : std::uint8_t {
    off,
    mod1, // LFO 1..4: one per instrument
    mod2,
    mod3,
    mod4,
    mod5, // Func 1 and 2: one per voice, restarted by its note
    mod6,
    ampEnv,   // Amp Envelope (0..1)
    fltEnv,   // Filter Envelope (0..1)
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
inline constexpr int kModSlotCount = 32;

constexpr ModSource modulatorSource(int mod) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::mod1) + std::clamp(mod, 0, kModCount - 1));
}
constexpr ModSource macroSource(int macro) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}

// Sources a voice has its own value of: a route from one of them is summed per voice.
constexpr bool isPerVoiceSource(ModSource s) noexcept {
    return s == ModSource::mod5 || s == ModSource::mod6 || s == ModSource::ampEnv || s == ModSource::fltEnv ||
           s == ModSource::key || s == ModSource::vel || s == ModSource::voiceRnd || s == ModSource::bend ||
           s == ModSource::pressure || s == ModSource::slide;
}

struct ModSourceInfo {
    std::string_view name;
    std::string_view tag;
    bool bipolar = false;
};

inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},         {"LFO 1", "L1", true},   {"LFO 2", "L2", true},      {"LFO 3", "L3", true},
    {"LFO 4", "L4", true},      {"Func 1", "F1", true},  {"Func 2", "F2", true},     {"Amp Env", "AEnv", false},
    {"Flt Env", "FEnv", false}, {"Key", "Key", true},    {"Velocity", "Vel", false}, {"Bend", "Bnd", true},
    {"Wheel", "Whl", false},    {"Slide", "Sld", true},  {"Pressure", "AT", false},  {"Voice Rnd", "Rnd", true},
    {"Macro 1", "1", false},    {"Macro 2", "2", false}, {"Macro 3", "3", false},    {"Macro 4", "4", false},
    {"Macro 5", "5", false},    {"Macro 6", "6", false}, {"Macro 7", "7", false},    {"Macro 8", "8", false},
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
    using Matrix = vn::Matrix;
    static constexpr int count = kModCount;
    static constexpr const auto& rates = kModRateQuarters;
    using Field = ModField;
    static constexpr ParamId scale = ParamId::motion;
    static constexpr ModSource source(int mod) noexcept { return modulatorSource(mod); }
};

using ModCurves = hba::core::ModCurves<MotionTraits>;
using ModConfigs = hba::core::ModConfigs<MotionTraits>;

inline ModCurves defaultModCurves() {
    using hba::dsp::Segment;
    ModCurves curves{};
    for (int m = 0; m < kLfoCount; ++m) {
        auto& c = curves[static_cast<std::size_t>(m)];
        c.count = 2;
        c.points[0] = {0.0f, 1.0f, 0.0f, Segment::smooth};
        c.points[1] = {0.5f, -1.0f, 0.0f, Segment::smooth};
    }
    // Func 1: a strike, a dip and a rise to the loop point, looping while the note is held.
    auto& f1 = curves[static_cast<std::size_t>(kLfoCount)];
    f1.count = 5;
    f1.points[0] = {0.0f, -1.0f, 0.0f, Segment::line};
    f1.points[1] = {0.06f, 1.0f, -0.4f, Segment::line};
    f1.points[2] = {0.22f, -0.2f, 0.3f, Segment::line};
    f1.points[3] = {0.55f, 0.5f, 0.0f, Segment::smooth};
    f1.points[4] = {0.8f, -1.0f, 0.0f, Segment::line};
    // Func 2: four held steps.
    auto& f2 = curves[static_cast<std::size_t>(kLfoCount + 1)];
    f2.count = 4;
    f2.points[0] = {0.0f, 1.0f, 0.0f, Segment::hold};
    f2.points[1] = {0.25f, -0.4f, 0.0f, Segment::hold};
    f2.points[2] = {0.5f, 0.6f, 0.0f, Segment::hold};
    f2.points[3] = {0.75f, -1.0f, 0.0f, Segment::hold};
    return curves;
}

inline MacroNames defaultMacroNames() {
    return {"Window", "Morph", "Crunch", "Clock", "Bite", "Scan", "Decay", "Space"};
}

std::optional<ModSource> findModSource(std::string_view name);
std::optional<ModDest> findModDest(std::string_view key);

} // namespace vn
