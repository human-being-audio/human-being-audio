// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "StateStore.h"
#include "dt/preset.h"

#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>

namespace dt {

struct PresetTraits {
    using Preset = dt::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        StateStore& stateStore;
    };
    static constexpr const char* nameProperty = "DatumPresetName";
    static constexpr std::string_view opening = "";
    static constexpr auto order = hba::host::PresetOrder::byFile;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serializePreset(preset); }
    // Its parameters (not Quality, the sequencer's run or the reference bass), its patch and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace dt
