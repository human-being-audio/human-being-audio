// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PatternStore.h"
#include "cl/lanes.h"
#include "cl/preset.h"

#include <hba/host/curve_store.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <string>
#include <vector>

namespace cl {

// The two expression lanes' curves, in the plugin state (lane1Curve, lane2Curve) and mailed to the audio thread.
using CurveStore = hba::host::CurveStore<kLaneCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, PatternStore& patterns);

    const std::vector<Preset>& all() const { return presets_; }
    std::string currentName() const;
    int currentIndex() const;

    void load(int index);
    void step(int delta);
    bool save(const juce::String& name);
    void setCurrentName(const std::string& name);
    void clearCurrentName();

  private:
    static juce::File userDirectory();
    void scan();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    PatternStore& patterns_;
    std::vector<Preset> presets_;
};

} // namespace cl
