// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ImprintStore.h"
#include "RouteStore.h"
#include "pf/modulators.h"
#include "pf/preset.h"

#include <hba/host/curve_store.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <string>
#include <vector>

namespace pf {

// The Motion modulators' drawn curves live on the APVTS root and reach the audio thread through the shared store.
using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, ImprintStore& imprint, RouteStore& routes);

    void scan();
    const std::vector<Preset>& all() const noexcept { return presets_; }
    // The user presets the last scan could not read ("name: why"): one saved by Pole Field 1.x is in another form.
    const std::vector<std::string>& skippedUserPresets() const noexcept { return skipped_; }
    std::string currentName() const;
    int currentIndex() const;

    // Applies a preset: its parameters (Quality stays the session's), routes, macro names, curves and imprint.
    void load(int index);
    void step(int delta);
    bool save(const juce::String& name);
    void setCurrentName(const std::string& name);

    static juce::File userDirectory();

  private:
    std::optional<Preset> parseUser(std::string_view json);

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    ImprintStore& imprint_;
    RouteStore& routes_;
    std::vector<Preset> presets_;
    std::vector<std::string> skipped_;
};

} // namespace pf
