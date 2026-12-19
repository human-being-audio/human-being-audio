// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ss/groove.h"
#include "ss/modulation.h"
#include "ss/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace ss {

inline constexpr int kPresetSchemaVersion = 1;

struct Preset {
    std::string name{"Init"};
    std::string category{"Init"};
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
    GroovePattern groove = defaultGroovePattern();
};

// Session-level workflow & CPU preferences stay outside preset recall.
constexpr bool presetCarries(ParamId id) noexcept { return id != ParamId::quality && id != ParamId::touchPlay; }

inline ModRoutes defaultRoutes() noexcept { return ModRoutes{}; }

std::string serializePreset(const Preset& preset);
std::optional<Preset> parsePreset(std::string_view jsonText, std::string* error = nullptr);

std::string serialiseRoutes(const ModRoutes& routes);
ModRoutes parseRoutes(std::string_view jsonText);
std::string serialiseMacroNames(const MacroNames& names);
std::optional<MacroNames> parseMacroNames(std::string_view jsonText);
std::string serialiseGroove(const GroovePattern& groove);
GroovePattern parseGroove(std::string_view jsonText);

} // namespace ss
