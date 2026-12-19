// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A preset is one flat JSON object: "name", "category", every parameter's key with its value in real units
// (percentages 0..1, times in ms, choices by label, toggles as booleans; the eight macros' values are
// "macro1".."macro8"), "macroNames" (eight names), "modMatrix" (the active routes, slot 0 by convention the
// default Velocity -> Force route (sb::defaultRoutes); a preset without "modMatrix" gets it; each
// {"source": "Env 1", "dest": "bodyHz", "amount": 0.5} with a "map" of [x, y, tension, segment] points when
// the route bends its source), and the drawn curves: "env1Curve" and "env2Curve" always, "lfoCurve" while
// the LFO plays it. Missing keys take their defaults; an unknown key or a bad value rejects the preset.
//
// Presets written before this format (version 2: parameters nested under "params", percentages 0..100,
// decays as one-pole time constants, the built-in macroPunch/Tight/Metal/Smack) still parse: they are
// converted to the parameters as they are now, sounding the same.
#pragma once

#include "sb/modulation.h"
#include "sb/params.h"

#include <hba/dsp/curve.h>

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace sb {

inline constexpr std::array<std::string_view, 5> kPresetCategories{"Snare", "Clap & Slap", "Metallic", "Toms",
                                                                   "FX & Hats"};
using FactoryOrder = hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile>;

inline constexpr int kPresetVersion = 3;

struct PresetData {
    std::string name = "Neuro Crack 185Hz";
    std::string category = "Snare";
    Params params = Params::defaults();
    MacroNames macroNames = defaultMacroNames();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
};

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error = nullptr);
std::string serialisePresetJson(const PresetData& preset);

// "env1Curve", "env2Curve", "lfoCurve".
std::string modCurveKey(int curve);

// Session state on its own: the routes (every slot in place; an unreadable entry is an empty slot, an
// unreadable map a straight one), a curve, the macro names (one per line).
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<hba::dsp::Curve> parseCurve(std::string_view json);
std::string serialiseCurve(const hba::dsp::Curve& curve);

} // namespace sb
