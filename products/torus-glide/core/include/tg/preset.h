// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Torus Glide presets (JSON, version 2): the parameters under "params" (macro1..macro8 among them), the macros'
// names, the modulation matrix's routes (with their response maps), the Motion modulators' drawn curves
// ("mod1Curve".."mod4Curve", written for a modulator whose shape is Custom) and the chord scenes when they are not
// the voicing pack's. A version 1 preset, from Torus Glide 2.0 or earlier, is read in today's units, its two lanes
// as Mod 1 and Mod 2 with a route each.
#pragma once

#include "tg/chord_matrix.h"
#include "tg/modulation.h"
#include "tg/modulators.h"
#include "tg/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace tg {

inline constexpr std::array<std::string_view, 6> kPresetCategories{"Spiral",
                                                                   "Copedent",
                                                                   "M\xc3\xb6"
                                                                   "bius",
                                                                   "Lift Off",
                                                                   "Bent Keys",
                                                                   "Night Loops"};
using FactoryOrder = hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byFile>;

inline constexpr int kPresetVersion = 2;

struct PresetData {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
    SceneMatrix matrix = matrixForPack(0);
};

// A preset's parameters leave out what belongs to the session: Quality, Bypass and the pad's touch and hold.
bool presetCarries(ParamId id) noexcept;

std::optional<PresetData> parsePresetJson(std::string_view json, std::string* error = nullptr);
std::string serialisePresetJson(const PresetData& preset);

std::optional<SceneMatrix> parseMatrixJson(std::string_view json);
std::string serialiseMatrixJson(const SceneMatrix& matrix);

// Session state: every slot in order (an unreadable route is left empty, an unreadable list gives the defaults).
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);

std::string modCurveKey(int mod);

} // namespace tg
