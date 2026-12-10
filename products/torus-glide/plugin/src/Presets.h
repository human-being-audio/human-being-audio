// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "MatrixStore.h"
#include "RouteStore.h"
#include "tg/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <atomic>
#include <optional>
#include <string>
#include <string_view>

namespace tg {

// The Motion modulators' drawn curves.
using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = PresetData;
    struct Stores {
        Stores(juce::AudioProcessorValueTreeState& s, CurveStore& c, MatrixStore& m, RouteStore& r)
            : state(s), curves(c), matrix(m), routes(r) {}

        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        MatrixStore& matrix;
        RouteStore& routes;
        // The processor's guard on the Voicing Pack, set once it exists: a preset's own pack does not load its
        // chord scenes over the preset's.
        std::atomic<bool>* suppressPack = nullptr;
        std::atomic<int>* pendingPack = nullptr;
    };
    static constexpr const char* nameProperty = "TorusGlidePresetName";
    static constexpr std::string_view opening = "";
    static constexpr auto order = hba::host::PresetOrder::byFile;

    static hba::host::FactoryPresets factory();
    static int categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) {
        return parsePresetJson(json, error);
    }
    static std::string serialise(const Preset& preset) { return serialisePresetJson(preset); }
    // Its parameters (not the performance or Quality), curves, chord scenes, routes and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace tg
