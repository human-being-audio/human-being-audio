// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "cd/preset.h"
#include "cd/ui/model.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cd {

using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, Matrix& matrix);

    void scanPresets();
    std::vector<ui::PresetInfo> entries() const;
    int count() const noexcept {
        const juce::ScopedLock sl(nameLock_);
        return static_cast<int>(presets_.size());
    }
    int currentIndex() const noexcept {
        const juce::ScopedLock sl(nameLock_);
        return currentIndex_;
    }
    std::string currentName() const {
        const juce::ScopedLock sl(nameLock_);
        return currentName_;
    }
    std::optional<Preset> at(int index) const;

    void setCurrentName(std::string name, bool updateTree = true);
    void load(int index);
    void step(int delta);
    void loadInit();
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);
    bool removeUserPreset(int index);

    static juce::File userDirectory();
    // How the player's presets are read: the scan lists a file only when this reads it, and the library
    // imports one only then (HostPrograms::readerOf).
    static std::optional<Preset> parseUser(std::string_view json);

  private:
    void applyPreset(const Preset& data, int index, bool preserveRouting = true);
    void syncIndexFromName();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    Matrix& matrix_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    std::vector<Preset> presets_;
    mutable juce::CriticalSection nameLock_;
    int currentIndex_ = -1;
    std::string currentName_{"Stereo Parting Halo"};
};

} // namespace cd
