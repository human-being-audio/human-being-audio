// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Presets.h"

#include <LigaturePresetsData.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace lg {

namespace {

constexpr const char* kUserCategory = "User";

std::ptrdiff_t categoryRank(const std::string& category) {
    static constexpr std::array<std::string_view, 16> kOrder{
        "Essentials", "Long Bridges", "Pop",        "Garage", "House", "Deep House", "DnB",     "Liquid",
        "Trance",     "Neo-soul",     "Afro House", "Drill",  "Lo-fi", "City Pop",   "Ambient", "Techno"};
    return std::find(kOrder.begin(), kOrder.end(), category) - kOrder.begin();
}

std::optional<Song> parsePreset(std::string_view json) { return parseSong(json); }

} // namespace

std::optional<Song> Presets::parseUser(std::string_view json) { return parsePreset(json); }

juce::File Presets::userDirectory() { return hba::host::studioUserDirectory("Ligature", "Presets"); }

Presets::Presets() { rescan(); }

void Presets::rescan() {
    presets_ = hba::host::scanFactoryPresets<Song>(
        LigaturePresetsData::namedResourceList, LigaturePresetsData::originalFilenames,
        LigaturePresetsData::namedResourceListSize, LigaturePresetsData::getNamedResource, parsePreset, categoryRank,
        true);
    hba::host::appendUserPresets(presets_, userDirectory(), parseUser, kUserCategory, true);
    if (presets_.empty())
        presets_.push_back(defaultSong());
}

int Presets::indexOf(const std::string& name) const {
    const auto it = std::find_if(presets_.begin(), presets_.end(), [&](const Song& s) { return s.name == name; });
    return it == presets_.end() ? -1 : static_cast<int>(it - presets_.begin());
}

int Presets::step(const std::string& currentName, int delta) const {
    return hba::host::wrappedStepIndex(indexOf(currentName), delta, static_cast<int>(presets_.size()));
}

hba::host::PresetSaveResult Presets::save(const std::string& name, const Song& song, bool replace) {
    Song copy = song;
    copy.name = hba::host::trimPresetName(name);
    copy.category = kUserCategory;
    auto result = hba::host::writeUserPreset(userDirectory(), copy.name, serialiseSong(copy), replace);
    if (result)
        rescan();
    return result;
}

} // namespace lg
