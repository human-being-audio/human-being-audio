// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <string>
#include <vector>

namespace livecut {

struct PresetEntry {
    std::string name;
    std::string category;
    std::string json;
};

// Factory + user JSON preset bank for Livecut Redux 2.0.
// Embedded factory presets live in LivecutPresetsData; user presets live in
// ~/Music/Human Being Audio/Livecut Redux/Presets/*.json.
//
// Loading a preset sets every parameter it names and returns the rest to their
// defaults, except the processing configuration (Processing Mode and Spectral
// Engine), which changes latency and needs an Apply: those keep their current
// values unless the preset names them.
class Presets {
  public:
    explicit Presets(juce::AudioProcessorValueTreeState& state);

    void scan();

    const std::vector<PresetEntry>& all() const { return entries_; }
    // The preset a fresh instance starts on.
    static constexpr const char* defaultName = "Cut Breaks";

    std::string currentName() const;
    void setCurrentName(const std::string& name);
    int currentIndex() const;
    int indexOf(const std::string& name) const;

    void load(int index);
    void step(int delta);
    bool saveToFile(const juce::File& file);

    static juce::File userDirectory();

  private:
    juce::AudioProcessorValueTreeState& state_;
    std::vector<PresetEntry> entries_;
};

} // namespace livecut
