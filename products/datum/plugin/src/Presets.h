// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "StateStore.h"
#include "dt/preset.h"
#include "dt/ui/model.h"

#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dt {

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, StateStore& stateStore);

    std::vector<ui::PresetInfo> entries() const;
    // Every preset as loaded (factory, then the user's), in the order entries() lists them.
    const std::vector<Preset>& all() const { return presets_; }
    std::string currentName() const { return currentName_; }
    void setCurrentName(std::string name);
    int currentIndex() const { return currentIndex_; }
    int count() const { return static_cast<int>(presets_.size()); }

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
    StateStore& stateStore_;
    std::vector<Preset> presets_;
    int currentIndex_ = 0;
    std::string currentName_;
};

} // namespace dt
