// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "PatternStore.h"
#include "cl/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <string>
#include <vector>

namespace cl {

// The two Motion modulators' drawn curves, in the plugin state and mailed to the audio thread.
using CurveStore = hba::host::CurveStore<kMotionCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, PatternStore& patterns, Matrix& matrix);

    const std::vector<Preset>& all() const { return presets_; }
    std::string currentName() const;
    int currentIndex() const;

    void load(int index);
    void step(int delta);
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);
    void setCurrentName(const std::string& name);
    void clearCurrentName();

  private:
    static juce::File userDirectory();
    void scan();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    PatternStore& patterns_;
    Matrix& matrix_;
    std::vector<Preset> presets_;
};

} // namespace cl
