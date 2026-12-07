// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ImprintStore.h"
#include "RouteStore.h"
#include "pf/modulators.h"
#include "pf/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pf {

// The Motion modulators' drawn curves live on the APVTS root and reach the audio thread through the shared store.
using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, ImprintStore& imprint, RouteStore& routes);

    void scan();
    const std::vector<Preset>& all() const noexcept { return presets_; }
    std::string currentName() const;
    int currentIndex() const;

    // Applies a preset: its parameters (Quality stays the session's), routes, macro names, curves and imprint.
    void load(int index);
    void step(int delta);
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);
    void setCurrentName(const std::string& name);

    static juce::File userDirectory();
    // How the player's presets are read: the scan lists a file only when this reads it, and the library
    // imports one only then (HostPrograms::readerOf).
    static std::optional<Preset> parseUser(std::string_view json);

  private:
    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    ImprintStore& imprint_;
    RouteStore& routes_;
    std::vector<Preset> presets_;
};

} // namespace pf
