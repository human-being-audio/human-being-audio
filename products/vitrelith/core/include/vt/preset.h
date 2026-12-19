// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vt/modulation.h"
#include "vt/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace vt {

inline constexpr int kPresetSchemaVersion = 1;

struct Preset {
    std::string name{"Init"};
    std::string category{"Init"};
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    FreeCurves freeCurves = defaultFreeCurves();
    MacroNames macroNames = defaultMacroNames();
};

// Session-level workflow & CPU preferences stay outside preset recall.
constexpr bool presetCarries(ParamId id) noexcept {
    return id != ParamId::quality && id != ParamId::touchPlay && id != ParamId::refPitch;
}

inline ModRoutes defaultRoutes() noexcept { return ModRoutes{}; }

std::string serializePreset(const Preset& preset);
std::optional<Preset> parsePreset(std::string_view jsonText, std::string* error = nullptr);

// Session-state helpers for hba::host::RouteStore and Free EG persistence.
std::string serialiseRoutes(const ModRoutes& routes);
ModRoutes parseRoutes(std::string_view jsonText);
std::string serialiseMacroNames(const MacroNames& names);
std::optional<MacroNames> parseMacroNames(std::string_view jsonText);
std::string serialiseFreeCurves(const FreeCurves& curves);
FreeCurves parseFreeCurves(std::string_view jsonText);

} // namespace vt
