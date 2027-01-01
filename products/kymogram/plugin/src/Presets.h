// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "RouteStore.h"
#include "vn/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>

namespace vn {

using CurveStore = hba::host::CurveStore<kModCount>;

class SampleStore;

struct PresetTraits {
    using Preset = vn::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        RouteStore& routes;
        SampleStore& samples;
    };
    static constexpr const char* nameProperty = "KymogramPresetName";
    static constexpr std::string_view opening = "";
    static constexpr auto order = hba::host::PresetOrder::byFile;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serializePreset(preset); }
    // What a preset carries (not Quality, the touch pad or the player's sample), its curves, routes and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace vn
