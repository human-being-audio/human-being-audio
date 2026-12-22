// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "cd/modulation.h"
#include "cd/modulators.h"
#include "cd/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace cd {

inline constexpr std::array<std::string_view, 10> kPresetCategories{
    "Stereo Parting",   "Kick-Sub Phase Lock", "Vocal & Lead Pocket", "Sympathetic Magnet", "STN & Drum Glue",
    "Master Bus Field", "Kick & Bass",         "Voice & Keys",        "Snare & Synth",      "Break & Reese"};
using FactoryOrder = hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile>;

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
