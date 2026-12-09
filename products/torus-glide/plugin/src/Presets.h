// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "MatrixStore.h"
#include "RouteStore.h"
#include "tg/preset.h"
#include "tg/ui/model.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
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

    std::vector<ui::PresetEntry> entries() const;
    // Every preset, factory and user, in the order entries() lists them.
    const std::vector<PresetData>& all() const { return presets_; }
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
    void setPackGuard(std::atomic<bool>* suppressPack, std::atomic<int>* pendingPack) noexcept {
        suppressPack_ = suppressPack;
        pendingPack_ = pendingPack;
    }

  private:
    void applyPreset(const PresetData& data, int index);
    void syncIndexFromName();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    MatrixStore& matrix_;
    RouteStore& routes_;
    std::atomic<bool>* suppressPack_ = nullptr;
    std::atomic<int>* pendingPack_ = nullptr;
    std::vector<PresetData> presets_;
    int currentIndex_ = 0;
    std::string currentName_;
};

} // namespace tg
