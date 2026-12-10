// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "PatternStore.h"
#include "cl/preset.h"
#include "cl/renamed.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace cl {

// The two Motion modulators' drawn curves, in the plugin state and mailed to the audio thread.
using CurveStore = hba::host::CurveStore<kMotionCount>;

struct PresetTraits {
    using Preset = cl::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        PatternStore& patterns;
        Matrix& matrix;
    };
    static constexpr const char* nameProperty = "presetName";
    // The parameters' defaults with an empty grid, which the session shows by this name.
    static constexpr std::string_view opening = "Default Beat";
    static constexpr bool loadsOpening = false;
    static constexpr auto order = hba::host::PresetOrder::byName;
    static constexpr auto& renamed = kRenamedPresets;

    static hba::host::FactoryPresets factory();
    static std::ptrdiff_t categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (a load neither engages nor releases Hold, nor moves the pad), curves, routes, macro names and
    // patterns.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace cl
