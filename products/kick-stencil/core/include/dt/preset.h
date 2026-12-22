// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A preset is one flat JSON object: parameter key to value in real units (choices by label, toggles as
// booleans; missing keys take the default), plus "name" and "category"; "macroNames" (eight names);
// "modMatrix" (the routes, each {"source": "Velocity", "dest": "force", "amount": 0.3025} with a "map" of
// [x, y, tension, "line" | "smooth" | "hold"] points when the route bends its source); the drawn curves
// "env1Curve", "env2Curve" and "lfoCurve" (the same points); the kick's "pitchCurve" and "ampCurve"; the kit's
// "slots" and the sequencer's "steps".
//
// A Kick Stencil 1.x preset (no "modMatrix") still loads and plays as it did: its "velToPunch" becomes the Velocity
// route on Force, its velocity-scaled tones become Velocity routes on Beater tone and Noise tone (the values
// rescaled to what a full-velocity hit played), and its decay time constants become times to -60 dB.
#pragma once

#include "dt/modulation.h"
#include "dt/modulators.h"
#include "dt/params.h"
#include "dt/patch.h"
#include "dt/pattern.h"

#include <hba/dsp/envelope_curve.h>

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace dt {

inline constexpr std::array<std::string_view, 13> kPresetCategories{
    "Neurofunk",
    "Analog Twin-T",
    "Halftime & UKG",
    "Techno & Industrial",
    "Acoustic & Reference",
    "Sound System",
    "Electro",
    "Warehouse",
    "Breaks",
    "Live Room",
    "Micro",
    "Hardcore",
    "Cinema",
};
using FactoryOrder = hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile>;

struct Preset {
    std::string name = "Kick Stencil Neuro 52Hz";
    std::string category = "Neurofunk";
    Params params = Params::defaults();
    hba::dsp::EnvelopeCurve pitchCurve = hba::dsp::defaultKickPitchCurve();
    hba::dsp::EnvelopeCurve ampCurve = hba::dsp::defaultKickAmpCurve();
    ComposePattern pattern = defaultComposePattern();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();

    Patch patch() const { return {pitchCurve, ampCurve, pattern, routes, curves}; }
};

std::string serializePreset(const Preset& preset);
std::optional<Preset> parsePreset(std::string_view jsonText, std::string* errorOut = nullptr);

// The routes on their own, every slot in place, for session state. An unreadable entry is an empty slot.
ModRoutes parseRoutes(std::string_view json);
std::string serializeRoutes(const ModRoutes& routes);
// The macro names and the modulators' curves on their own, for session state.
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serializeMacroNames(const MacroNames& names);
std::optional<ModCurves> parseModCurves(std::string_view json);
std::string serializeModCurves(const ModCurves& curves);
// The kick's pitch and amp curves and the kit's pattern on their own, for session state: the routes, the
// modulators' curves and the macro names have their own. The parser also reads the whole preset older sessions
// kept there, and takes only these from it: a route it cannot read does not lose the curves. The patch's other
// parts are their defaults; nullopt if the text is not a JSON object.
std::string serializeEnvelopesAndPattern(const Patch& patch);
std::optional<Patch> parseEnvelopesAndPattern(std::string_view json);

// "env1Curve", "env2Curve", "lfoCurve"
std::string_view modCurveKey(int modulator);

// Kick Stencil 1.x's representation, for presets and sessions written before 2.0.
namespace legacy {
// 1.x's decay times were time constants; 2.0's are times to -60 dB.
inline constexpr float kDecayToT60 = 6.9077553f;
// 1.x scaled Beater Hz by 0.65 + 0.65 velocity and Noise Hz by 0.55 + 0.65 velocity: 2.0 stores what a
// full-velocity hit plays.
inline constexpr float kBeaterFullVelocity = 1.3f;
inline constexpr float kNoiseFullVelocity = 1.2f;
} // namespace legacy

} // namespace dt
