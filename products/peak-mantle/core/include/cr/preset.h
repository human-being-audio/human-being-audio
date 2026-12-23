// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "cr/modulation.h"
#include "cr/modulators.h"
#include "cr/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace cr {

inline constexpr int kPresetVersion = 1;

struct Preset {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

// A preset's parameters leave out what belongs to the session: Latency (the delay the track can take), Oversample (the
// CPU the player gives it), Lock Mix and Delta.
bool presetCarries(ParamId id) noexcept;

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);

std::string modCurveKey(int mod);

} // namespace cr
