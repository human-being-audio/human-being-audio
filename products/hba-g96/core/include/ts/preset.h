// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ts/modulation.h"
#include "ts/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace ts {

inline constexpr int kPresetSchemaVersion = 1;

inline constexpr std::array<std::string_view, 11> kPresetCategories{
    "Init", "Cinema", "DnB", "IDM", "Club", "Hip-Hop", "Wave", "Sound Systems", "After Hours", "Toy Box", "Cathedrals"};
using FactoryOrder = hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile>;

struct Preset {
    std::string name{"Init"};
    std::string category{"Init"};
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

// Parameters excluded from presets (session-level workflow, tuning & CPU preferences).
constexpr bool presetCarries(ParamId id) noexcept {
    return id != ParamId::quality && id != ParamId::touchPlay && id != ParamId::refPitch;
}

inline ModRoutes defaultRoutes() noexcept { return ModRoutes{}; }

std::string serializePreset(const Preset& preset);
std::optional<Preset> parsePreset(std::string_view jsonText, std::string* error = nullptr);

// Session-state helpers for hba::host::RouteStore.
std::string serialiseRoutes(const ModRoutes& routes);
ModRoutes parseRoutes(std::string_view jsonText);
std::string serialiseMacroNames(const MacroNames& names);
std::optional<MacroNames> parseMacroNames(std::string_view jsonText);

} // namespace ts
