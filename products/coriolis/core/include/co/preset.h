// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "co/modulation.h"
#include "co/modulators.h"
#include "co/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace co {

inline constexpr int kPresetVersion = 1;

struct Preset {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

bool presetCarries(ParamId id) noexcept;

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);
std::optional<ModCurves> parseModCurves(std::string_view json);
std::string serialiseModCurves(const ModCurves& curves);

std::string modCurveKey(int mod);

} // namespace co
