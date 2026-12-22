// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "KickStore.h"
#include "RouteStore.h"
#include "dt/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>

namespace dt {

using CurveStore = hba::host::CurveStore<kModulatorCount>;

struct PresetTraits : FactoryOrder {
    using Preset = dt::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        RouteStore& modulation;
        KickStore& kick;
    };
    static constexpr const char* nameProperty = "KickStencilPresetName";

    static hba::host::FactoryPresets factory();
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serializePreset(preset); }
    // Its parameters (not Quality, the sequencer's run or the reference bass), its patch and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace dt
