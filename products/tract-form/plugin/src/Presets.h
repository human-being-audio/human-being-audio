// Factory presets (embedded) and user presets (~/Music/Human Being Audio/Tract Form/Presets).
#pragma once

#include "Matrix.h"
#include "Parameters.h"
#include "tf/preset.h"
#include "tf/renamed.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace tf {

// The modulators' drawn curves. They are not host parameters: they live in the session state, are
// edited on the message thread, and reach the audio thread through the store's mailbox.
using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits {
    using Preset = tf::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        Matrix& matrix;
    };
    static constexpr const char* nameProperty = "presetName";
    // The factory preset the parameters' defaults already are.
    static constexpr std::string_view opening = "Coupled Reese";
    static constexpr bool loadsOpening = false;
    static constexpr auto order = hba::host::PresetOrder::byName;
    static constexpr auto& renamed = kRenamedPresets;

    static hba::host::FactoryPresets factory();
    static std::ptrdiff_t categoryRank(const std::string& category);
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (not Quality, a machine setting), curves, routes and macro names.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace tf
