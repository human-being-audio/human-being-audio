// SPDX-License-Identifier: AGPL-3.0-or-later
// Factory songs (embedded JSON) and user songs in ~/Music/Human Being Audio/Ligature/Presets.
#pragma once

#include "lg/song.h"

#include <hba/host/preset_save.h>
#include <juce_core/juce_core.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lg {

class Presets {
  public:
    Presets();

    const std::vector<Song>& all() const { return presets_; }
    int indexOf(const std::string& name) const;
    int step(const std::string& currentName, int delta) const; // -1 when there are none
    hba::host::PresetSaveResult save(const std::string& name, const Song& song, bool replace = false);
    void rescan();

    static juce::File userDirectory();
    // How the player's presets are read: the scan lists a file only when this reads it, and the library
    // imports one only then (HostPrograms::readerOf).
    static std::optional<Song> parseUser(std::string_view json);

  private:
    std::vector<Song> presets_;
};

} // namespace lg
