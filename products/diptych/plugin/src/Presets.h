// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "RouteStore.h"
#include "dp/modulators.h"
#include "dp/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace dp {

// The Motion modulators' drawn curves live on the APVTS root and reach the audio thread through the shared store.
using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits : hba::core::InitFirst {
    using Preset = dp::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        RouteStore& routes;
    };
    static constexpr const char* nameProperty = "presetName";

    static hba::host::FactoryPresets factory();
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (Quality stays the session's), curves, routes and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace dp
