// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "GrooveStore.h"
#include "RouteStore.h"
#include "ss/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <atomic>
#include <optional>
#include <string>
#include <string_view>

namespace ss {

using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = ss::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        GrooveStore& groove;
        RouteStore& routes;
        const std::atomic<bool>& grooveLocked;
    };
    static constexpr const char* nameProperty = "SistrumPresetName";
    static constexpr std::string_view opening = "";
    static constexpr auto order = hba::host::PresetOrder::byFile;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serializePreset(preset); }
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace ss
