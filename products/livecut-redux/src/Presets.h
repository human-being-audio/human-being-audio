// SPDX-License-Identifier: GPL-3.0-or-later
// The factory presets (embedded) and the user's (~/Music/Human Being Audio/Livecut Redux/Presets/*.json), in the
// lc/preset.h format. Loading one sets every parameter it carries (all but Cut and Latch, the performer's hand: a
// parameter it leaves out takes its default), the routes, the drawn curves and the macros' names.
#pragma once

#include "RouteStore.h"

#include <lc/modulators.h>
#include <lc/preset.h>

#include <hba/host/curve_store.h>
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
    ~Presets();

    // The preset a new instance starts on.
    static constexpr const char* defaultName = "Cut Breaks";

    std::vector<PresetEntry> entries() const;
    // Every preset, factory and user, in the order entries() lists them.
    const std::vector<lc::PresetData>& all() const { return presets_; }
    // The user presets the last scan could not read ("name: why"), each also written to JUCE's log: one saved by
    // Livecut Redux 2.1 or earlier is in other units and is not converted.
    const std::vector<std::string>& skippedUserPresets() const { return skipped_; }
    std::string currentName() const { return currentName_; }
    void setCurrentName(std::string name);
    int currentIndex() const { return currentIndex_; }
    int indexOf(const std::string& name) const;

    void load(int index);
    void step(int delta);
    // A preset as data (lc-render, tests): every parameter it carries, its routes, curves and names.
    void apply(const lc::PresetData& data);
    // The session as a preset named `name`.
    lc::PresetData capture(const std::string& name) const;
    bool saveToFile(const juce::File& file);
    void saveUserPresetAsync();
    void reloadFromState();
    void scan();

    static juce::File userDirectory();

  private:
    std::optional<lc::PresetData> parseUser(std::string_view json);
    void syncIndexFromName();

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    RouteStore& routes_;
    std::vector<lc::PresetData> presets_;
    std::vector<std::string> skipped_;
    int currentIndex_ = -1;
    std::string currentName_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::shared_ptr<bool> alive_{std::make_shared<bool>(true)};
};

} // namespace livecut
