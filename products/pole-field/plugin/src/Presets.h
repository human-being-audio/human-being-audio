// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ImprintStore.h"
#include "RouteStore.h"
#include "pf/modulators.h"
#include "pf/preset.h"
#include "pf/renamed.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace pf {

// The Motion modulators' drawn curves live on the APVTS root and reach the audio thread through the shared store.
using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = pf::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        ImprintStore& imprint;
        RouteStore& routes;
    };
    static constexpr const char* nameProperty = "presetName";
    static constexpr std::string_view opening = "Neuro Chew";
    static constexpr auto order = hba::host::PresetOrder::byName;
    static constexpr auto& renamed = kRenamedPresets;
    static constexpr bool earlierFolder = true;

    static hba::host::FactoryPresets factory();
    static std::ptrdiff_t categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (Quality stays the session's), curves, routes, macro names and imprint.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace pf
