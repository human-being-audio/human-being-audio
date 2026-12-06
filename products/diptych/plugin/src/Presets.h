// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "RouteStore.h"
#include "dp/modulators.h"
#include "dp/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <string>
#include <vector>

namespace dp {

// The Motion modulators' drawn curves live on the APVTS root and reach the audio thread through the shared store.
using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, RouteStore& routes);

    void scan();
    const std::vector<Preset>& all() const noexcept { return presets_; }
    std::string currentName() const;
    int currentIndex() const;

    // Applies a preset: its parameters (Quality stays the session's), routes, macro names and curves.
    void load(int index);
    void step(int delta);
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);
    void setCurrentName(const std::string& name);

    static juce::File userDirectory();

  private:
    std::optional<Preset> parseUser(std::string_view json);

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    RouteStore& routes_;
    std::vector<Preset> presets_;
};

} // namespace dp
