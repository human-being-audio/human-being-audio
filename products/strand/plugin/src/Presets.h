// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "RouteStore.h"
#include "sn/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>

namespace sn {

using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = sn::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        RouteStore& routes;
    };
    static constexpr const char* nameProperty = "StrandPresetName";
    static constexpr std::string_view opening = "Night Ferry";
    static constexpr auto order = hba::host::PresetOrder::byFile;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serializePreset(preset); }
    // Its parameters (not Quality or the touch pad), curves, routes and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace sn
