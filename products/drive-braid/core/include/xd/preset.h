// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Drive Braid presets store every sound parameter, macro names, routes with responses and via sources
// and the Motion modulators' drawn curves ("mod1Curve".."mod4Curve", written for a modulator whose shape is
// Custom). The session keeps the same pieces (the routes in every slot, as the player placed them).
#pragma once

#include "xd/modulation.h"
#include "xd/modulators.h"
#include "xd/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace xd {

inline constexpr int kPresetVersion = 1;

struct Preset {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

// On preset load Quality stays put and Monitor returns to Normal.
bool presetCarries(ParamId id) noexcept;

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

// Session state: every slot in order (an unreadable route is left empty, an unreadable list gives the defaults).
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);

std::string modCurveKey(int mod);

} // namespace xd
