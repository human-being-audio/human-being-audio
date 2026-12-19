// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kindred kits (JSON, the studio's preset layout, version 1): the parameters under "params", the macros' names, the
// matrix's routes and the Motion modulators' drawn curves, with the kit's own document: "pads" (each pad's label by
// its role's name, its sound by SHA-256 with a reference and a name, its lock, and "fill" for a recipe's pad), "chain"
// and "patterns" (A and B, sixteen velocities a pad). The factory's kits are recipes: they name no sound, and the
// player's library fills their pads. The session keeps the same pieces.
#pragma once

#include "kd/kit.h"
#include "kd/modulation.h"
#include "kd/params.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace kd {

inline constexpr int kPresetVersion = 1;

struct Preset {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
    Kit kit;
};

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

// The kit's document alone, as the session keeps it; nullopt unless the text is a whole, valid document.
std::optional<Kit> parseKit(std::string_view json, std::string* error = nullptr);
std::string serialiseKit(const Kit& kit);

// What a recipe's pads draw with: the same name gives the same kit from the same library.
std::uint64_t recipeSeed(std::string_view name) noexcept;

// Session state: every slot in order (an unreadable route is left empty, an unreadable list gives the defaults).
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);

std::string modCurveKey(int mod);

} // namespace kd
