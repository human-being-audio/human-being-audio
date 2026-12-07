// Factory presets (embedded) and user presets (~/Music/Human Being Audio/Tract Form/Presets).
#pragma once

#include "Matrix.h"
#include "Parameters.h"
#include "tf/preset.h"

#include <hba/host/curve_store.h>
#include <hba/host/preset_save.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tf {

// The modulators' drawn curves. They are not host parameters: they live in the session state, are
// edited on the message thread, and reach the audio thread through the store's mailbox.
using CurveStore = hba::host::CurveStore<kModCount>;

class Presets {
  public:
    Presets(juce::AudioProcessorValueTreeState& state, CurveStore& curves, Matrix& matrix);

    const std::vector<Preset>& all() const { return presets_; }
    std::string currentName() const;
    void setCurrentName(const std::string& name);

    void load(int index);
    void step(int delta);
    // Writes the current parameters, curves, routes and macro names as a user preset and selects it.
    hba::host::PresetSaveResult save(const std::string& name, bool replace = false);

    static juce::File userDirectory();
    // How the player's presets are read: the scan lists a file only when this reads it, and the library
    // imports one only then (HostPrograms::readerOf).
    static std::optional<Preset> parseUser(std::string_view json);
    void scan();

  private:
    int currentIndex() const;

    juce::AudioProcessorValueTreeState& state_;
    CurveStore& curves_;
    Matrix& matrix_;
    std::vector<Preset> presets_;
};

} // namespace tf
