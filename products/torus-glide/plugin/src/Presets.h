// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "MatrixStore.h"
#include "RouteStore.h"
#include "tg/preset.h"
#include "tg/ui/model.h"

#include <hba/host/curve_store.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tg {

// The Motion modulators' drawn curves.
using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, MatrixStore& matrix, RouteStore& routes);
    ~Presets();

    std::vector<ui::PresetEntry> entries() const;
    // Every preset, factory and user, in the order entries() lists them.
    const std::vector<PresetData>& all() const { return presets_; }
    // The user presets the last scan could not read ("name: why"), each also written to JUCE's log: one saved by
    // Torus Glide 2.1 or earlier is in other units and is not converted.
    const std::vector<std::string>& skippedUserPresets() const { return skipped_; }
    std::string currentName() const { return currentName_; }
    void setCurrentName(std::string name);
    int currentIndex() const { return currentIndex_; }

    void load(int index);
    void step(int delta);
    void saveUserPresetAsync();
    void reloadFromState();

    static juce::File userDirectory();

  private:
    void scanPresets();
    void applyPreset(const PresetData& data, int index);
    void syncIndexFromName();
    std::optional<PresetData> parseUser(std::string_view json);

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    MatrixStore& matrix_;
    RouteStore& routes_;
    std::vector<PresetData> presets_;
    std::vector<std::string> skipped_;
    int currentIndex_ = 0;
    std::string currentName_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
};

} // namespace tg
