// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Matrix.h"
#include "bn/preset.h"
#include "bn/renamed.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>

namespace bn {

using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = bn::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        Matrix& matrix;
    };
    static constexpr const char* nameProperty = "BenchPresetName";
    static constexpr std::string_view opening = "STN Surgical Sculpt";
    static constexpr auto order = hba::host::PresetOrder::byFile;
    static constexpr auto userOrder = hba::host::PresetOrder::byName;
    static constexpr auto& renamed = kRenamedPresets;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (not Quality or the audition loop), curves, routes, macro names and drawn LUT.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace bn
