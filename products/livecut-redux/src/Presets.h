// SPDX-License-Identifier: GPL-3.0-or-later
// The factory presets (embedded) and the user's (~/Music/Human Being Audio/Livecut Redux/Presets/*.json), in the
// lc/preset.h format. Loading one sets every parameter it carries (all but Cut and Latch, the performer's hand: a
// parameter it leaves out takes its default), the routes, the drawn curves and the macros' names.
#pragma once

#include "RouteStore.h"

#include <lc/modulators.h>
#include <lc/preset.h>

#include <hba/host/curve_store.h>
#include <hba/host/preset_bank.h>
#include <hba/host/preset_save.h>
#include <hba/core/user_library.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace livecut {

// The Motion modulators' drawn curves.
using CurveStore = hba::host::CurveStore<lc::kModCount>;

struct PresetEntry {
    std::string name;
    std::string category;
};

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, RouteStore& routes);

    // The preset a new instance starts on.
    static constexpr const char* defaultName = "First Response";

    std::vector<PresetEntry> entries() const;
    hba::core::PresetScan libraryScan;
    hba::host::PresetSelection selection;

    // Every preset, factory and user, in the order entries() lists them.
    const std::vector<lc::PresetData>& all() const { return presets_; }
    std::string currentName() const { return currentName_; }
    void setCurrentName(std::string name);
    void userPresetWritten(const std::string& name, const std::string& category);
    int selectedIndex() const { return selected_ ? currentIndex_ : -1; }
    int currentIndex() const { return currentIndex_; }
    int indexOf(const std::string& name) const;

    void load(int index);
    void step(int delta);
    // A preset as data: every parameter it carries, its routes, curves and names.
    void apply(const lc::PresetData& data);
    // The session as a preset named `name`.
    lc::PresetData capture(const std::string& name) const;
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);
    void reloadFromState();
    void scan();

    static juce::File userDirectory();
    // How the player's presets are read: the scan lists a file only when this reads it, and the library
    // imports one only then (HostPrograms::readerOf).
    static std::optional<lc::PresetData> parseUser(std::string_view json);

  private:
    static const std::vector<lc::PresetData>& factoryPresets();
    void applyValues(const lc::PresetData& data);
    void selectPreset(const std::string& name, int index);
    void syncIndexFromName();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    RouteStore& routes_;
    std::vector<lc::PresetData> presets_;
    int factoryCount_ = 0;
    int currentIndex_ = -1;
    bool selected_ = false;
    std::string currentName_;
};

} // namespace livecut
