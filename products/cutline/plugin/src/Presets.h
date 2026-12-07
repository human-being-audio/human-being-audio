// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "PatternStore.h"
#include "cl/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <optional>
#include <string>
#include <string_view>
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
    // A restored session's preset name as the bank names it now (kRenamedPresets).
    void reloadFromState();
    void scan();
    static juce::File userDirectory();
    // How the player's presets are read: the scan lists a file only when this reads it, and the library
    // imports one only then (HostPrograms::readerOf).
    static std::optional<Preset> parseUser(std::string_view json);

  private:
    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    PatternStore& patterns_;
    Matrix& matrix_;
    std::vector<Preset> presets_;
};

} // namespace cl
