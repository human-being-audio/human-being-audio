// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tf/modulation.h"
#include "tf/fseq.h"
#include "tf/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace tf {

inline constexpr std::array<std::string_view, 12> kPresetCategories{
    "Bass", "Riffs", "Arps", "Melodies", "Leads", "Keys", "Pads", "Choirs", "Percussion", "Textures", "FX", "Init",
};
struct FactoryOrder : hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile> {
    static constexpr std::string_view opening = "Mouthprint";
};

inline constexpr int kPresetSchemaVersion = 1;

struct Preset {
    std::string name{"Init"};
    std::string category{"Init"};
    std::string genre;
    int bpm = 0;
    std::string searchTerms() const;
    Params params{};
    ModRoutes routes{};
    Fseq sequence = defaultFseq();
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

} // namespace tf
