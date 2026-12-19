// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sistrum 32-slot via-scaled modulation matrix and 4 Motion curve modulators.
#pragma once

#include "ss/params.h"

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

namespace ss {

enum class ModSource : std::uint8_t {
    off,
    mod1,
    mod2,
    mod3,
    mod4,
    clutch,   // Live physical hi-hat foot-clutch & CC4 pedal openness (0..1)
    plateEnv, // Live bronze plate shimmer & energy envelope (0..1)
    shaker,   // Live PhISEM shaker particle collision activity (0..1)
    hitEnv,   // Active hit decay envelope (0..1)
    key,      // Note pitch relative to middle C / 48 (-1..1)
    vel,      // Hit velocity (0..1)
    bend,     // Pitch bend (-1..1)
    wheel,    // Mod wheel CC1 (0..1)
    slide,    // CC74 / MPE slide (-1..1)
    pressure, // Aftertouch / MPE pressure (0..1)
    voiceRnd, // Per-hit deterministic human variation (-1..1)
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

struct ModSourceInfo {
    std::string_view name;
    std::string_view tag;
    bool bipolar = false;
};

inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},        {"Mod 1", "M1", true},    {"Mod 2", "M2", true},      {"Mod 3", "M3", true},
    {"Mod 4", "M4", true},     {"Clutch", "Clt", false}, {"Plate", "Plt", false},    {"Shaker", "Shk", false},
    {"Hit Env", "Env", false}, {"Key", "Key", true},     {"Velocity", "Vel", false}, {"Bend", "Bnd", true},
    {"Wheel", "Whl", false},   {"Slide", "Sld", true},   {"Pressure", "AT", false},  {"Hit Rnd", "Rnd", true},
    {"Macro 1", "1", false},   {"Macro 2", "2", false},  {"Macro 3", "3", false},    {"Macro 4", "4", false},
    {"Macro 5", "5", false},   {"Macro 6", "6", false},  {"Macro 7", "7", false},    {"Macro 8", "8", false},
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
    using Matrix = ss::Matrix;
    static constexpr int count = kModCount;
    static constexpr const auto& rates = kModRateQuarters;
    using Field = ModField;
    static constexpr ParamId scale = ParamId::motion;
    static constexpr ModSource source(int mod) noexcept { return modulatorSource(mod); }
};

using ModCurves = hba::core::ModCurves<MotionTraits>;
using ModConfigs = hba::core::ModConfigs<MotionTraits>;

inline ModCurves defaultModCurves() {
    ModCurves curves{};
    for (auto& c : curves) {
        c.count = 2;
        c.points[0] = {0.0f, 1.0f, 0.0f, hba::dsp::Segment::smooth};
        c.points[1] = {0.5f, -1.0f, 0.0f, hba::dsp::Segment::smooth};
    }
    return curves;
}

inline MacroNames defaultMacroNames() {
    return {"Clutch", "Metal", "Bronze", "Shaker", "Decay", "Air", "Drive", "Room"};
}

std::optional<ModSource> findModSource(std::string_view name);
std::optional<ModDest> findModDest(std::string_view key);

} // namespace ss
