// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "rc/modulation.h"
#include "rc/modulators.h"
#include "rc/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace rc {

inline constexpr int kPresetVersion = 1;

struct Preset {
    std::string name = "Init";
    std::string category = "Init";
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    MacroNames macroNames = defaultMacroNames();
    ModCurves curves = defaultModCurves();
};

std::string modCurveKey(int mod);
bool presetCarries(ParamId id) noexcept;

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

inline std::optional<Preset> fromJson(std::string_view jsonText) { return parsePreset(jsonText); }
inline std::string toJson(const Preset& preset) { return serialisePreset(preset); }

ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);

std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);

std::optional<ModCurves> parseModCurves(std::string_view json);
std::string serialiseModCurves(const ModCurves& curves);

} // namespace rc
