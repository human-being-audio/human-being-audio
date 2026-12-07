// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "RouteStore.h"
#include "ap/modulators.h"
#include "ap/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ap {

using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, RouteStore& routes);

    void scan();
    const std::vector<Preset>& all() const noexcept { return presets_; }
    std::string currentName() const;
    int currentIndex() const;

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
    RouteStore& routes_;
    std::vector<Preset> presets_;
};

} // namespace ap
