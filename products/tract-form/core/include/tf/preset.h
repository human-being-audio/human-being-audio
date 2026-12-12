// A preset is one flat JSON object: parameter key to value in real units, plus "name" and "category".
// Choices are stored by label, toggles as booleans. Missing keys take the default.
// A modulator whose shape is Custom also carries its drawn curve as "mod1Curve" (and so on): a list of
// [x, y, tension, "line" | "smooth" | "hold"] points.
// "macroNames" lists the eight macros' names, and "modMatrix" the routes, each
// {"source": "Mod 1", "dest": "reach", "amount": 0.5} (a source's name and a parameter's key), with a
// "map" of [x, y, tension, segment] points when the route bends its source (none reads it straight). A preset
// without "modMatrix" plays the default patch's routes; one with it and without "macroNames" leaves the
// macros unnamed.
#pragma once

#include "tf/modulation.h"
#include "tf/modulators.h"
#include "tf/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace tf {

inline constexpr std::array<std::string_view, 6> kPresetCategories{"Rollers", "Classic", "Vocal",
                                                                   "Reese",   "Sub",     "Pluck & Stab"};
struct FactoryOrder : hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byName> {
    // The factory preset the parameters' defaults already are.
    static constexpr std::string_view opening = "Coupled Reese";
    static constexpr bool loadsOpening = false;
};

struct Preset {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

// The routes on their own, every slot in place, for session state. An unreadable entry is an empty slot.
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);

// "mod1Curve".."mod6Curve"
std::string modCurveKey(int mod);
}
