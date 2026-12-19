// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Pole Field presets (JSON, version 2): the parameters under "params" (macro1..macro8 among them), the macros'
// names, the modulation matrix's routes (with their response maps), the Motion modulators' drawn curves
// ("mod1Curve".."mod4Curve", written for a modulator whose shape is Custom) and the Imprint Cube's imprinted
// corners. The session keeps the same pieces (the routes in every slot, as the player placed them).
#pragma once

#include "pf/cubes.h"
#include "pf/modulation.h"
#include "pf/modulators.h"
#include "pf/params.h"

#include <hba/core/preset_order.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace pf {

inline constexpr std::array<std::string_view, 7> kPresetCategories{"Neuro",    "Talk",     "Phase", "Metal",
                                                                   "Env & FM", "Acoustic", "Breaks"};
struct FactoryOrder : hba::core::CategoryOrder<kPresetCategories, hba::core::PresetOrder::byName> {
    static constexpr std::string_view opening = "Neuro Chew";
};

inline constexpr int kPresetVersion = 2;

struct Preset {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
    ImprintData imprint{};
};

// A preset's parameters leave out what belongs to the session: Quality (the CPU the player gives it).
bool presetCarries(ParamId id) noexcept;

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

std::optional<ImprintData> parseImprint(std::string_view json);
std::string serialiseImprint(const ImprintData& imprint);

// Session state: every slot in order (an unreadable route is left empty, an unreadable list gives the defaults).
ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);

std::string modCurveKey(int mod);

} // namespace pf
