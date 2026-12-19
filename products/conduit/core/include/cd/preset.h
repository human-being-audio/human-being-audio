// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "cd/modulation.h"
#include "cd/modulators.h"
#include "cd/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace cd {

struct Preset {
    std::string name = "Init";
    std::string category = "Stereo Parting";
    Params params = Params::defaults();
    ModCurves curves = defaultModCurves();
    ModRoutes routes = defaultRoutes();
    MacroNames macroNames = defaultMacroNames();
};

std::string modCurveKey(int mod);
std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);

} // namespace cd
