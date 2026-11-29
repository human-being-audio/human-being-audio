// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ImprintStore.h"
#include "pf/lanes.h"
#include "pf/preset.h"

#include <hba/host/curve_store.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <string>
#include <vector>

namespace pf {

// Lane curves live on the APVTS root and reach the audio thread through the shared mailbox store.
using CurveStore = hba::host::CurveStore<kLaneCount>;

class Presets {
public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, ImprintStore& imprint);

    void scan();
    const std::vector<Preset>& all() const noexcept { return presets_; }
    std::string currentName() const;
    int currentIndex() const;

    void load(int index);
    void step(int delta);
    bool save(const juce::String& name);
    void setCurrentName(const std::string& name);

    static juce::File userDirectory();

  private:
    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    ImprintStore& imprint_;
    std::vector<Preset> presets_;
};

}
