// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hitglide's 32-slot modulation matrix on hba::core::ModMatrix with per-route MapCurve, via scaling,
// and Fusion as a first-class live modulation source.
#pragma once

#include "rc/params.h"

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

namespace rc {

enum class ModSource : std::uint8_t {
    off,
    mod1,
    mod2,
    mod3,
    mod4,
    env,
    fusion,
    key,
    bend,
    wheel,
    slide,
    pressure,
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
    std::string_view tag;
    bool bipolar = false;
};

inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},      {"Mod 1", "M1", true},   {"Mod 2", "M2", true},    {"Mod 3", "M3", true},
    {"Mod 4", "M4", true},   {"Env", "Env", false},   {"Fusion", "Fus", false}, {"Key", "Key", true},
    {"Bend", "Bnd", true},   {"Wheel", "Whl", false}, {"Slide", "Sld", true},   {"Pressure", "AT", false},
    {"Macro 1", "1", false}, {"Macro 2", "2", false}, {"Macro 3", "3", false},  {"Macro 4", "4", false},
    {"Macro 5", "5", false}, {"Macro 6", "6", false}, {"Macro 7", "7", false},  {"Macro 8", "8", false},
}};

constexpr const ModSourceInfo& modSourceInfo(ModSource source) noexcept {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1)];
}
std::optional<ModSource> findModSource(std::string_view name);

inline constexpr int kModSlotCount = 32;
using Matrix = hba::core::ModMatrix<ParamId, ModSource, kParams, kModSources, kModSlotCount>;
using ModDest = Matrix::Dest;
using ModDestInfo = Matrix::DestInfo;
inline constexpr int kModDestCount = Matrix::kDestCount;
inline constexpr auto& kModDests = Matrix::kDests;
static_assert(kModDestCount < 256, "ModDest is a byte");

constexpr const ModDestInfo& modDestInfo(ModDest dest) noexcept { return Matrix::destInfo(dest); }
constexpr std::optional<ModDest> modDestFor(ParamId id) noexcept { return Matrix::destFor(id); }

static_assert(!modDestFor(ParamId::macro1) && !modDestFor(ParamId::shape) && !modDestFor(ParamId::trigger) &&
                  !modDestFor(ParamId::reverse) && !modDestFor(ParamId::freeze) && !modDestFor(ParamId::subLock) &&
                  !modDestFor(ParamId::limit),
              "macros, toggles and choices are not modulation destinations");

using ModRoute = Matrix::Route;
using ModRoutes = Matrix::Routes;
using MacroNames = std::array<std::string, kMacroCount>;
using ModSourceValues = Matrix::SourceValues;
using ModSums = Matrix::Sums;

inline constexpr double kKeyRootMidi = 60.0;
inline constexpr double kKeySpanSemitones = 48.0;
constexpr double keySourceValue(double note) noexcept {
    return std::clamp((note - kKeyRootMidi) / kKeySpanSemitones, -1.0, 1.0);
}
constexpr double bendSourceValue(double semitones) noexcept {
    return std::clamp(semitones / kKeySpanSemitones, -1.0, 1.0);
}

ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map = {},
                   ModSource via = ModSource::off) noexcept;

ModRoutes defaultRoutes() noexcept;
MacroNames defaultMacroNames();

inline Matrix::Sums modSums(const ModRoutes& routes, const ModSourceValues& sources,
                            Matrix::Sends& sends) noexcept HBA_NONBLOCKING {
    return Matrix::sums(routes, sources, sends);
}
inline Matrix::Sums modSums(const ModRoutes& routes, const ModSourceValues& sources) noexcept HBA_NONBLOCKING {
    return Matrix::sums(routes, sources);
}

inline Params playedParams(const Params& base, const Matrix::Sums& sums) noexcept HBA_NONBLOCKING {
    return Matrix::apply(base, sums);
}

inline constexpr std::array<ModSource, 5> kHeldMidiSources{
    ModSource::key, ModSource::bend, ModSource::wheel, ModSource::slide, ModSource::pressure,
};

ModSourceValues restingSources(const Params& params) noexcept;
ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept;

} // namespace rc
