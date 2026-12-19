// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "vl/preset.h"
#include "vl/renamed.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace vl {

using CurveStore = hba::host::CurveStore<kLfoLaneCount>;

// Macro names in a session's state tree: one property, the eight names on separate lines.
MacroNames readMacroNames(const juce::ValueTree& state);
void writeMacroNames(juce::ValueTree& state, const MacroNames& names);

struct PresetTraits {
    using Preset = vl::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        std::function<ModMatrix()> getMatrix;
        std::function<void(const ModMatrix&)> setMatrix;
    };
    static constexpr const char* nameProperty = "ValencePresetName";
    static constexpr std::string_view opening = "";
    static constexpr auto order = hba::host::PresetOrder::byFile;
    static constexpr auto& renamed = kRenamedPresets;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (not Quality), curves, matrix and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace vl
