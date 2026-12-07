// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "cn/preset.h"
#include "cn/ui/model.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cn {

using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    using AutoCaptureFn = std::function<void(const Params&, bool)>;

    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, Matrix& matrix,
            AutoCaptureFn onAutoCapture = {});

    void scanPresets();
    std::vector<ui::PresetInfo> entries() const;
    int count() const noexcept { return static_cast<int>(presets_.size()); }
    int currentIndex() const noexcept {
        const juce::ScopedLock sl(nameLock_);
        return currentIndex_;
    }
    std::string currentName() const {
        const juce::ScopedLock sl(nameLock_);
        return currentName_;
    }
    const Preset* at(int index) const;

    void setCurrentName(std::string name, bool updateTree = true);
    void load(int index);
    void step(int delta);
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);

    static juce::File userDirectory();
    // How the player's presets are read: the scan lists a file only when this reads it, and the library
    // imports one only then (HostPrograms::readerOf).
    static std::optional<Preset> parseUser(std::string_view json);

  private:
    void applyPreset(const Preset& data, int index);
    void syncIndexFromName();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    Matrix& matrix_;
    AutoCaptureFn onAutoCapture_;
    std::array<juce::RangedAudioParameter*, kParamCount> params_{};
    std::vector<Preset> presets_;
    mutable juce::CriticalSection nameLock_;
    int currentIndex_ = -1;
    std::string currentName_{"Geodesic Choir"};
};

} // namespace cn
