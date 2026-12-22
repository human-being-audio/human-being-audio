// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "bn/lut_adaa.h"
#include "bn/modulation.h"
#include "bn/modulators.h"
#include "bn/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace bn {

inline constexpr std::array<std::string_view, 7> kPresetCategories{
    "STN Surgical",   "Neuro Bass",       "Breakbeat & Drums", "Chaos FM/PLL",
    "LUT Shaper Lab", "Multiband Master", "Signature"};

struct FactoryOrder : hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile> {
    static constexpr std::string_view opening = "STN Surgical Sculpt";
};

struct Preset {
    std::string name{"Init"};
    std::string category{"STN Surgical"};
    Params params = Params::defaults();
    ModCurves curves = defaultModCurves();
    ModRoutes routes = defaultRoutes();
    MacroNames macroNames = defaultMacroNames();
    MapCurve lutCurve = defaultLutCurve();
};

std::string modCurveKey(int mod);
std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
MapCurve parseLutCurve(std::string_view json);
std::string serialiseLutCurve(const MapCurve& curve);

} // namespace bn
