// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Subprint 2.0 preset representation (JSON with params, 32-slot matrix + MapCurves,
// 6 custom curves, 8 macro names, and the Strata prints it plays over).
#pragma once

#include "ln/print_recipe.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ln {

inline constexpr std::array<std::string_view, 12> kPresetCategories{
    "Strata",       "Reese",      "Neuro",     "Digital",      "Halftime",  "Sub",
    "Pirate Radio", "Steel Mill", "Night Bus", "Sound System", "Call Back", "Ghost Prints"};
using FactoryOrder = hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile>;

struct Preset : Patch {
    std::string name;
    std::string category;
    bool autoPrint = false;
    int printRoot = kDefaultPrintRoot;
    int printStacks = 0;       // 0 = Gen 2, 1 = Gen 3, 2 = Gen 4, each printed from the preset's own sound
    std::vector<Patch> prints; // or each print's own sound, the first at the bottom
};

inline constexpr int kMaxPresetPrints = 32;

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

// The prints `preset` plays over, in the order they are made; none for a preset without any.
std::vector<PrintRecipe> printRecipes(const Preset& preset, double sampleRate, double bpm);
// Has `preset` make `prints` again: from its own sound where that makes the same ones, as every preset before 2.3 does,
// else from each print's own.
void keepPrints(Preset& preset, const std::vector<PrintRecipe>& prints);

std::optional<Patch> parsePatch(std::string_view json);
std::string serialisePatch(const Patch& patch);

ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);

std::string modCurveKey(int mod);

} // namespace ln
