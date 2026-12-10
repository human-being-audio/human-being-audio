// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "cn/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace cn {

using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = cn::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        Matrix& matrix;
        // A loaded preset's parameters, and whether it captures a sculpt as it loads.
        std::function<void(const Params&, bool autoCapture)> onAutoCapture;
    };
    static constexpr const char* nameProperty = "ContinuumPresetName";
    static constexpr std::string_view opening = "Geodesic Choir";
    static constexpr auto order = hba::host::PresetOrder::byFile;
    static constexpr auto userOrder = hba::host::PresetOrder::byName;
    // Loading may capture a sculpt, which reaches members the processor builds after the bank: it loads the opening
    // preset itself once they exist.
    static constexpr bool loadsOpening = false;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (not Quality or the audition loop), curves, routes and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace cn
