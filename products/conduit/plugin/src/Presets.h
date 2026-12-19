// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Matrix.h"
#include "cd/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>

namespace cd {

using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = cd::Preset;
    struct Stores {
        Stores(juce::AudioProcessorValueTreeState& s, CurveStore& c, Matrix& m) : state(s), curves(c), matrix(m) {}

        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        Matrix& matrix;
        // This instance has loaded a preset, and so set the routing. Not the session's: a host's restore keeps the
        // track's wiring through every later load, whatever the session names.
        bool loaded = false;
    };
    static constexpr const char* nameProperty = "ConduitPresetName";
    static constexpr std::string_view opening = "";
    static constexpr auto order = hba::host::PresetOrder::byFile;
    static constexpr auto userOrder = hba::host::PresetOrder::byName;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (not Quality or the monitoring), curves, routes and macro names. The first a new instance loads
    // sets the routing too; every later one keeps the track's Sidechain, Self or Peer Bus wiring.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace cd
