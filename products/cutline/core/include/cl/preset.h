// SPDX-License-Identifier: AGPL-3.0-or-later
// A Cutline preset: name, category, parameter values by key, the macros' names, the modulation matrix, the Motion
// modulators' drawn curves and a groove bank. Presets carry "format": 3. Anything older is rejected with
// kOldFormatError (cl/groove_json.h).
#pragma once

#include "cl/curve.h"
#include "cl/groove.h"
#include "cl/modulation.h"
#include "cl/params.h"

#include <optional>
#include <string>
#include <string_view>

namespace cl {

struct Preset {
    std::string name;
    std::string category;
    Params params;
    MacroNames macroNames{};
    ModRoutes routes{};
    MotionCurves curves = defaultMotionCurves();
    GrooveBank bank{};
};

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

std::optional<Curve> parseCurve(std::string_view json);
std::string serialiseCurve(const Curve& curve);

// The matrix as plugin state writes it (every slot), and back; anything unreadable is an empty slot.
std::string serialiseRoutes(const ModRoutes& routes);
ModRoutes parseRoutes(std::string_view json);

// The JSON key of a Motion modulator's drawn curve: "motion1Curve".
std::string motionCurveKey(int motion);

} // namespace cl
