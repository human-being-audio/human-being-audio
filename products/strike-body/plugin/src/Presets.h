// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Matrix.h"
#include "sb/preset.h"
#include "sb/ui/model.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <string>
#include <vector>

namespace sb {

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, hba::host::CurveStore<kModCurveCount>& curves, Matrix& matrix);

    std::vector<ui::PresetEntry> entries() const;
    const std::vector<PresetData>& all() const { return presets_; }
    std::string currentName() const { return currentName_; }
    void setCurrentName(std::string name);
    int currentIndex() const { return currentIndex_; }

    void load(int index);
    void step(int delta);
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);
    void reloadFromState();

    static juce::File userDirectory();

  private:
    static std::optional<PresetData> parseJson(std::string_view json);
    void scanPresets();
    void applyPreset(const PresetData& data, int index);
    void syncIndexFromName();

    juce::AudioProcessorValueTreeState& state_;
    hba::host::CurveStore<kModCurveCount>& curves_;
    Matrix& matrix_;
    std::vector<PresetData> presets_;
    int currentIndex_ = 0;
    std::string currentName_;
};

} // namespace sb
