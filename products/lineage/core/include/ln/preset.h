// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lineage 2.0 preset representation (JSON with params, 32-slot matrix + MapCurves,
// 6 custom curves, 8 macro names, and deterministic Strata autoPrint + printRoot).
#pragma once

#include "ln/modulation.h"
#include "ln/modulators.h"
#include "ln/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace ln {

inline constexpr std::array<std::string_view, 6> kPresetCategories{"Strata",  "Reese",    "Neuro",
                                                                   "Digital", "Halftime", "Sub"};
using FactoryOrder = hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile>;

inline constexpr int kDefaultPrintRoot = 29; // F1 (43.65 Hz)

struct Preset {
    std::string name;
    std::string category;
    bool autoPrint = false;
    int printRoot = kDefaultPrintRoot;
    int printStacks = 0; // 0 = Gen 2, 1 = Gen 3, 2 = Gen 4 re-sculpted stack on autoPrint
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);

std::string modCurveKey(int mod);

} // namespace ln
