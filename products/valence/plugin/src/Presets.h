// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "vl/preset.h"
#include "vl/ui/model.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vl {

using CurveStore = hba::host::CurveStore<kLfoLaneCount>;

// Macro names in a session's state tree: one property, the eight names on separate lines.
MacroNames readMacroNames(const juce::ValueTree& state);
void writeMacroNames(juce::ValueTree& state, const MacroNames& names);

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, std::function<ModMatrix()> getMatrix,
            std::function<void(const ModMatrix&)> setMatrix);

    static juce::File userDirectory();
    // How the player's presets are read: the scan lists a file only when this reads it, and the library
    // imports one only then (HostPrograms::readerOf).
    static std::optional<Preset> parseUser(std::string_view json);

    std::vector<ui::PresetInfo> entries() const;
    std::string currentName() const { return currentName_; }
    bool params(int index, Params& out) const {
        if (index < 0 || index >= static_cast<int>(presets_.size()))
            return false;
        out = presets_[static_cast<std::size_t>(index)].params;
        return true;
    }
    void setCurrentName(std::string name);

    void load(int index);
    void step(int delta);
    // Writes the current parameters, curves, matrix and macro names as a user preset and selects it. Nothing
    // changes, and the result says why, when the name is unusable, it is taken and `replace` is not set, or the
    // file cannot be written.
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);
    void reloadFromState();
    void scanPresets();

  private:
    void syncIndexFromName();
    void applyPreset(const Preset& data, int index);

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    std::function<ModMatrix()> getMatrix_;
    std::function<void(const ModMatrix&)> setMatrix_;
    std::vector<Preset> presets_;
    std::string currentName_;
    int currentIndex_ = 0;
};

} // namespace vl
