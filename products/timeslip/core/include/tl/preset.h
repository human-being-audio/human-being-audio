// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tl/modulation.h"
#include "tl/modulators.h"
#include "tl/params.h"
#include "tl/timeslip_math.h"

#include <optional>
#include <string>
#include <string_view>

namespace tl {

inline constexpr int kPresetVersion = 1;

struct Preset {
    std::string name;
    std::string category;
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
    SlotBank slots = defaultSlotBank();
};

bool presetCarries(ParamId id) noexcept;

std::optional<Preset> parsePreset(std::string_view json, std::string* error = nullptr);
std::string serialisePreset(const Preset& preset);

ModRoutes parseRoutes(std::string_view json);
std::string serialiseRoutes(const ModRoutes& routes);
std::optional<MacroNames> parseMacroNames(std::string_view json);
std::string serialiseMacroNames(const MacroNames& names);
SlotBank parseSlotBank(std::string_view json);
std::string serialiseSlotBank(const SlotBank& slots);

std::string modCurveKey(int mod);

} // namespace tl
