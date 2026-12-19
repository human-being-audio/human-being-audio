// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vr/modulation.h"
#include "vr/params.h"
#include "vr/sequencer.h"

#include <optional>
#include <string>
#include <string_view>

namespace vr {

inline constexpr int kPresetSchemaVersion = 1;

struct Preset {
    std::string name{"Init"};
    std::string category{"Init"};
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    MacroNames macroNames = defaultMacroNames();
    SeqPattern sequence = defaultSeqPattern();
};

// Session-level workflow & CPU preferences stay outside preset recall.
constexpr bool presetCarries(ParamId id) noexcept { return id != ParamId::quality && id != ParamId::touchPlay; }

inline ModRoutes defaultRoutes() noexcept { return ModRoutes{}; }

std::string serializePreset(const Preset& preset);
std::optional<Preset> parsePreset(std::string_view jsonText, std::string* error = nullptr);

// Session-state helpers for hba::host::RouteStore and Sequencer persistence.
std::string serialiseRoutes(const ModRoutes& routes);
ModRoutes parseRoutes(std::string_view jsonText);
std::string serialiseMacroNames(const MacroNames& names);
std::optional<MacroNames> parseMacroNames(std::string_view jsonText);
std::string serialiseSequence(const SeqPattern& seq);
SeqPattern parseSequence(std::string_view jsonText);

} // namespace vr
