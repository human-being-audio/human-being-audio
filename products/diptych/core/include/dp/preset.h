// SPDX-License-Identifier: AGPL-3.0-or-later
// Diptych presets (JSON, version 1): the parameters under "params" (macro1..macro8 among them; a filter's model by
// its name), the macros' names, the modulation matrix's routes (with their response maps and what scales them),
// and the Motion modulators' drawn curves ("mod1Curve".."mod4Curve", written for a modulator whose shape is
// Custom). The session keeps the same pieces (the routes in every slot, as the player placed them).
#pragma once

#include "dp/modulation.h"
#include "dp/modulators.h"
#include "dp/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace dp {

inline constexpr int kPresetVersion = 1;

struct Preset {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

// A preset's parameters leave out what belongs to the session: Quality (the CPU the player gives it).
bool presetCarries(ParamId id) noexcept;

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

// Session state: every slot in order (an unreadable route is left empty, an unreadable list gives the defaults).
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);
std::optional<ModCurves> parseModCurves(std::string_view json);
std::string serialiseModCurves(const ModCurves& curves);

std::string modCurveKey(int mod);

} // namespace dp
