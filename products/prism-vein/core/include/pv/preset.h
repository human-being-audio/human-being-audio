// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Prism Vein presets (JSON, version 2): the parameters under "params" (macro1..macro8 among them), the four chords
// ("chords": root first), the macros' names, the modulation matrix's routes (with their response maps) and the
// Motion modulators' drawn curves ("mod1Curve".."mod4Curve", written for a modulator whose shape is Custom).
#pragma once

#include "pv/chords.h"
#include "pv/modulation.h"
#include "pv/modulators.h"
#include "pv/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace pv {

inline constexpr std::array<std::string_view, 10> kPresetCategories{
    "Resonate", "Drums",       "Bass",       "Vocode",       "Freeze",
    "Utility",  "Drum Chords", "Steel Bass", "Voice Prints", "Afterimages"};
using FactoryOrder = hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile>;

inline constexpr int kPresetVersion = 2;

struct PresetData {
    std::string name = "Init";
    std::string category = "Color";
    Params params = Params::defaults();
    Chords chords = defaultChords();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
};

// A preset's parameters leave out what belongs to the session: Quality, Latency and the demo loop.
bool presetCarries(ParamId id) noexcept;

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error = nullptr);
std::string serialisePresetJson(const PresetData& preset);

// Session state: every slot in order (an unreadable route is left empty, an unreadable list gives the defaults).
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);

std::string modCurveKey(int mod);

} // namespace pv
