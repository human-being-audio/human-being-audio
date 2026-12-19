// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Matrix.h"
#include "sb/preset.h"
#include "sb/renamed.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>

namespace sb {

struct PresetTraits : FactoryOrder {
    using Preset = PresetData;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        hba::host::CurveStore<kModCurveCount>& curves;
        Matrix& matrix;
    };
    static constexpr const char* nameProperty = "StrikeBodyPresetName";
    static constexpr auto& renamed = kRenamedPresets;

    static hba::host::FactoryPresets factory();
    static std::optional<Preset> parse(std::string_view json, std::string* error) {
        return parsePresetJson(json, error);
    }
    static std::string serialise(const Preset& preset) { return serialisePresetJson(preset); }
    // Its parameters (not Quality or Bypass), routes, macro names and curves.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace sb
