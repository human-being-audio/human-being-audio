// SPDX-License-Identifier: AGPL-3.0-or-later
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

struct PresetTraits {
    using Preset = PresetData;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        hba::host::CurveStore<kModCurveCount>& curves;
        Matrix& matrix;
    };
    static constexpr const char* nameProperty = "StrikeBodyPresetName";
    static constexpr std::string_view opening = "";
    static constexpr auto order = hba::host::PresetOrder::byFile;
    static constexpr auto& renamed = kRenamedPresets;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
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
