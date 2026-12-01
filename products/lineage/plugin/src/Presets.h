// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "ln/modulators.h"
#include "ln/preset.h"
#include "ln/ui/model.h"

#include <hba/host/curve_store.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ln {

using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    using AutoPrintFn = std::function<void(const Params&, const ModRoutes&, const ModCurves&, bool autoPrint,
                                           int printRoot, int printStacks)>;
    using PrintMetaFn = std::function<void(int& rootMidi, int& stacks)>;

    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, Matrix& matrix, AutoPrintFn onAutoPrint = {},
            PrintMetaFn printMeta = {});
    ~Presets();

    const std::vector<Preset>& all() const { return presets_; }
    std::vector<ui::PresetInfo> entries() const;
    std::string currentName() const { return currentName_; }
    void setCurrentName(std::string name);
    int currentIndex() const { return currentIndex_; }
    int count() const { return static_cast<int>(presets_.size()); }

    void load(int index);
    void step(int delta);
    bool save(const juce::String& name);
    void reloadFromState();

    static juce::File userDirectory();

  private:
    void scanPresets();
    void applyPreset(const Preset& data, int index);
    void syncIndexFromName();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    Matrix& matrix_;
    AutoPrintFn onAutoPrint_;
    PrintMetaFn printMeta_;
    std::vector<Preset> presets_;
    int currentIndex_ = 0;
    std::string currentName_;
};

} // namespace ln
