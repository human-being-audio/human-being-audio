// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ChordStore.h"
#include "RouteStore.h"
#include "pv/preset.h"
#include "pv/ui/model.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace pv {

// The Motion modulators' drawn curves.
using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, ChordStore& chords, RouteStore& routes);

    std::vector<ui::PresetEntry> entries() const;
    // Every preset, factory and user, in the order entries() lists them.
    const std::vector<PresetData>& all() const { return presets_; }
    int count() const noexcept { return static_cast<int>(presets_.size()); }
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
    static std::optional<PresetData> parseUser(std::string_view json);
    void scanPresets();

  private:
    void applyPreset(const PresetData& data, int index);
    void syncIndexFromName();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    ChordStore& chords_;
    RouteStore& routes_;
    std::vector<PresetData> presets_;
    int currentIndex_ = 0;
    std::string currentName_;
};

} // namespace pv
