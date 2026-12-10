// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "RouteStore.h"
#include "ct/preset.h"
#include "ct/ui/model.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ct {

using CurveStore = hba::host::CurveStore<kModCount>;
using FreeCurveStore = hba::host::CurveStore<kFreeEgCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, FreeCurveStore& freeCurves,
            RouteStore& modulation);

    static juce::File userDirectory();
    static std::optional<Preset> parseUser(std::string_view json);

    std::vector<ui::PresetInfo> entries() const;
    std::string currentName() const {
        std::scoped_lock lock(nameMutex_);
        return currentName_;
    }
    bool presetAt(int index, Preset& out) const {
        if (index < 0 || index >= static_cast<int>(presets_.size()))
            return false;
        out = presets_[static_cast<std::size_t>(index)];
        return true;
    }
    void setCurrentName(std::string name);

    void load(int index);
    void step(int delta);
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);
    void reloadFromState();
    void scanPresets();

  private:
    void syncIndexFromName();
    void applyPreset(const Preset& data, int index);

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    FreeCurveStore& freeCurves_;
    RouteStore& modulation_;
    mutable std::mutex nameMutex_;
    std::vector<Preset> presets_;
    std::string currentName_;
    int currentIndex_ = 0;
};

} // namespace ct
