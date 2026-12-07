// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "ln/modulators.h"
#include "ln/preset.h"
#include "ln/ui/model.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ln {

using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    using AutoPrintFn = std::function<void(const Params&, const ModRoutes&, const ModCurves&, bool autoPrint,
                                           int printRoot, int printStacks)>;
    using PrintMetaFn = std::function<void(bool& hasPrint, int& rootMidi, int& stacks)>;

    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, Matrix& matrix, AutoPrintFn onAutoPrint = {},
            PrintMetaFn printMeta = {});

    const std::vector<Preset>& all() const { return presets_; }
    std::vector<ui::PresetInfo> entries() const;
    std::string currentName() const { return currentName_; }
    void setCurrentName(std::string name);
    int currentIndex() const { return currentIndex_; }

    void load(int index);
    void step(int delta);
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);
    void reloadFromState();

    static juce::File userDirectory();
    // How the player's presets are read: the scan lists a file only when this reads it, and the library
    // imports one only then (HostPrograms::readerOf).
    static std::optional<Preset> parseUser(std::string_view json);
    void scanPresets();

  private:
    void applyPreset(const Preset& data, int index);
    void syncIndexFromName();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    Matrix& matrix_;
    AutoPrintFn onAutoPrint_;
    PrintMetaFn printMeta_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    std::vector<Preset> presets_;
    int currentIndex_ = 0;
    std::string currentName_;
};

} // namespace ln
