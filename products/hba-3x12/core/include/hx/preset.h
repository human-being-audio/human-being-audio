// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "hx/modulation.h"
#include "hx/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace hx {

inline constexpr std::array<std::string_view, 11> kPresetCategories{
    "Bass", "Keys", "Pads", "Plucks", "Leads", "Chords", "Textures", "Init", "SEQ", "Arpeggios", "ARP",
};
struct FactoryOrder : hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile> {
    static constexpr std::string_view opening = "Night Ferry";
};

inline constexpr int kPresetSchemaVersion = 1;

struct Preset {
    std::string name{"Init"};
    std::string category{"Init"};
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

// Session-level workflow & CPU preferences stay outside preset recall.
constexpr bool presetCarries(ParamId id) noexcept { return id != ParamId::quality && id != ParamId::touchPlay; }

inline ModRoutes defaultRoutes() noexcept { return ModRoutes{}; }

std::string serializePreset(const Preset& preset);
std::optional<Preset> parsePreset(std::string_view jsonText, std::string* error = nullptr);

// Session-state helpers for hba::host::RouteStore.
std::string serialiseRoutes(const ModRoutes& routes);
ModRoutes parseRoutes(std::string_view jsonText);
std::string serialiseMacroNames(const MacroNames& names);
std::optional<MacroNames> parseMacroNames(std::string_view jsonText);

} // namespace hx
