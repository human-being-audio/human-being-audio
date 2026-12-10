// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "RouteStore.h"
#include "ap/modulators.h"
#include "ap/preset.h"
#include "ap/renamed.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace ap {

using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = ap::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        RouteStore& routes;
    };
    static constexpr const char* nameProperty = "presetName";
    static constexpr std::string_view opening = "Init";
    static constexpr auto order = hba::host::PresetOrder::byName;
    static constexpr auto& renamed = kRenamedPresets;

    static hba::host::FactoryPresets factory();
    // The library's order: Init first, then every other category by its name (a preset by its name within one).
    static std::pair<int, std::string> categoryRank(const std::string& category) {
        return {category == "Init" ? 0 : 1, category};
    }
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (Mix Lock keeps the session's mix), curves, routes and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace ap
