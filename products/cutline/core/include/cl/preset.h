// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A Cutline preset: name, category, parameter values by key, the macros' names, the modulation matrix, the Motion
// modulators' drawn curves and a groove bank. Presets carry "format": 3. Anything older is rejected with
// kOldFormatError (cl/groove_json.h).
#pragma once

#include "cl/curve.h"
#include "cl/groove.h"
#include "cl/modulation.h"
#include "cl/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace cl {

inline constexpr std::array<std::string_view, 11> kPresetCategories{
    "Drum & Bass", "Halftime",    "Jungle",          "Breaks",      "Club",   "Bass Music",
    "Strike Body", "MIDI Slicer", "Call & Response", "Turnarounds", "Minimal"};
struct FactoryOrder : hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byName> {
    // The parameters' defaults with an empty grid, which the session shows by this name.
    static constexpr std::string_view opening = "Default Beat";
    static constexpr bool loadsOpening = false;
};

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

// The matrix as plugin state writes it (every slot), and back; anything unreadable is an empty slot.
std::string serialiseRoutes(const ModRoutes& routes);
ModRoutes parseRoutes(std::string_view json);

// The JSON key of a Motion modulator's drawn curve: "motion1Curve".
std::string motionCurveKey(int motion);

} // namespace cl
