// SPDX-License-Identifier: GPL-3.0-or-later
// Livecut Redux presets (JSON, "format": "livecut-redux-preset", version 3): the parameters under "params" by key
// (macro1..macro8 among them; a choice by its name, a toggle as true/false), the macros' names, the modulation
// matrix's routes ({"source": "Macro 1", "dest": "stutter", "amount": 0.4, "map": [[x, y, tension, "line"], ...]},
// the map written only when not empty, hba::core::readMapJson / writeMapJson) and the Motion modulators' drawn
// curves ("mod1Curve", "mod2Curve", written for a modulator whose shape is Custom). A parameter a preset leaves out
// takes its default (lc/params.h).
#pragma once

#include "lc/modulation.h"
#include "lc/modulators.h"
#include "lc/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace lc {

inline constexpr int kPresetVersion = 3;

struct PresetData {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

// A preset's parameters leave out what belongs to the performance and the session: Cut (held) and Latch.
bool presetCarries(ParamId id) noexcept;

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error = nullptr);
std::string serialisePresetJson(const PresetData& preset);

// Session state: every slot in order (an unreadable route is left empty, an unreadable list gives the defaults).
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);
std::optional<ModCurves> parseModCurves(std::string_view json);
std::string serialiseModCurves(const ModCurves& curves);

std::string modCurveKey(int mod);

} // namespace lc
