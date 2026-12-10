// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ChordStore.h"
#include "RouteStore.h"
#include "pv/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>

namespace pv {

// The Motion modulators' drawn curves.
using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = PresetData;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        ChordStore& chords;
        RouteStore& routes;
    };
    static constexpr const char* nameProperty = "PrismVeinPresetName";
    static constexpr std::string_view opening = "";
    static constexpr auto order = hba::host::PresetOrder::byFile;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    // A user preset saved by Prism Vein 1.0 has other engines and parameters and is not read.
    static std::optional<PresetData> parse(std::string_view json, std::string* error) {
        return parsePresetJson(json, error);
    }
    static std::string serialise(const PresetData& preset) { return serialisePresetJson(preset); }
    static void apply(Stores& stores, const PresetData& preset);
    static PresetData capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace pv
