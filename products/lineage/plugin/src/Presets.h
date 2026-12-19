// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Matrix.h"
#include "ln/modulators.h"
#include "ln/preset.h"
#include "ln/renamed.h"

#include <hba/host/curve_store.h>
#include <hba/host/studio_preset_bank.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace ln {

using CurveStore = hba::host::CurveStore<kModCount>;

struct PresetTraits : FactoryOrder {
    using Preset = ln::Preset;
    struct Stores {
        juce::AudioProcessorValueTreeState& state;
        CurveStore& curves;
        Matrix& matrix;
        // A loaded preset's print: rendered when it asks for one, cleared when it does not.
        std::function<void(const Params&, const ModRoutes&, const ModCurves&, bool autoPrint, int printRoot,
                           int printStacks)>
            onAutoPrint;
        // The print as it stands, for a saved preset to ask for it again.
        std::function<void(bool& hasPrint, int& rootMidi, int& stacks)> printMeta;
    };
    static constexpr const char* nameProperty = "LineagePresetName";
    static constexpr auto userOrder = hba::host::PresetOrder::byName;
    static constexpr auto& renamed = kRenamedPresets;

    static hba::host::FactoryPresets factory();
    static std::optional<Preset> parse(std::string_view json, std::string* error) { return parsePreset(json, error); }
    static std::string serialise(const Preset& preset) { return serialisePreset(preset); }
    // Its parameters (not Quality or the pad's touch and hold), curves, routes, macro names and print.
    static void apply(Stores& stores, const Preset& preset);
    static Preset capture(const Stores& stores);
};

using Presets = hba::host::StudioPresetBank<PresetTraits>;

} // namespace ln
