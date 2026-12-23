// SPDX-License-Identifier: GPL-3.0-or-later
// Shared factory & user preset bank scanning, sorting, stepping, and APVTS parameter helpers.
#pragma once

#include <hba/host/parameters.h>
#include <hba/host/preset_files.h>
#include <hba/host/preset_save.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <hba/core/preset_json.h>
#include <hba/core/preset_order.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace hba::host {

// A bank can change rows without changing the session name. Give the program list one
// explicit selection in place of its ordinary name notification, even for equal names.
struct PresetSelection {
    enum class Origin { factory, user };
    struct Listener : juce::ValueTree::Listener {
        virtual void presetSelected(Origin origin) = 0;
    };

    void publish(juce::ValueTree& session, const juce::Identifier& property, const juce::String& name,
                 Origin origin) const {
        session.setPropertyExcludingListener(listener, property, name, nullptr);
        if (listener != nullptr)
            listener->presetSelected(origin);
    }

    Listener* listener = nullptr;
};

// Every product keeps its user files (presets, bounces, captures) in
// ~/Music/Human Being Audio/<productFolder>/<leafFolder>.
inline juce::File studioUserDirectory(const juce::String& productFolder, const juce::String& leafFolder) {
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory)
        .getChildFile("Human Being Audio")
        .getChildFile(productFolder)
        .getChildFile(leafFolder);
}

// Every product saves the player's presets through this: see hba/host/preset_save.h.
inline PresetSaveResult writeUserPreset(const juce::File& directory, std::string_view name, std::string_view text,
                                        bool replace) {
    return writeUserPreset(utf8Path(directory.getFullPathName().toStdString()), name, text, replace);
}

using hba::core::wrappedStepIndex;

template <typename ParseFn> inline auto invokeParsePreset(ParseFn& parsePreset, std::string_view json) {
    if constexpr (requires { parsePreset(json); })
        return parsePreset(json);
    else
        return parsePreset(json, nullptr);
}

template <typename PresetT, typename GetResourceFn, typename ParseFn, typename RankFn>
inline std::vector<PresetT> scanFactoryPresets(const char* const* resourceNames, const char* const* originalFilenames,
                                               int count, GetResourceFn&& getResource, ParseFn&& parsePreset,
                                               RankFn&& categoryRank, bool sortByOriginalFilename = false,
                                               std::string_view opening = {}) {
    std::vector<hba::core::FactoryItem<PresetT>> items;
    items.reserve(static_cast<std::size_t>(std::max(0, count)));
    for (int i = 0; i < count; ++i) {
        int size = 0;
        const char* raw = getResource(resourceNames[i], size);
        if (raw == nullptr || size <= 0)
            continue;
        if (auto parsed = invokeParsePreset(parsePreset, std::string_view(raw, static_cast<std::size_t>(size)))) {
            items.push_back(
                {originalFilenames != nullptr ? std::string(originalFilenames[i]) : std::string{}, std::move(*parsed)});
        } else {
            jassertfalse;
        }
    }

    hba::core::orderFactoryPresets(items, categoryRank, sortByOriginalFilename, opening);
    return hba::core::factoryValues(std::move(items));
}

namespace detail {
// The player's presets in `directory` as the product reads them, each under its folder's category, in the order
// listUserPresetFiles gives (hba/host/preset_files.h).
template <typename PresetT, typename ParseFn>
std::vector<PresetT> readUserPresets(const juce::File& directory, ParseFn& parsePreset, const char* userCategory) {
    std::vector<PresetT> user;
    for (const auto& item : listUserPresetFiles(utf8Path(directory.getFullPathName().toStdString()), userCategory)) {
        PresetFileResult read;
        const auto text = hba::host::detail::readFileText(item.file, read);
        if (!text)
            continue;
        if (auto parsed = invokeParsePreset(parsePreset, *text)) {
            if (parsed->name.empty())
                parsed->name = listedText(item.file.stem());
            parsed->category = item.category;
            user.push_back(std::move(*parsed));
        }
    }
    return user;
}

// The folder's own category first, then the sub-folders' by name; within each, by preset name.
template <typename PresetT> void sortUserPresets(std::vector<PresetT>& user, std::string_view userCategory) {
    std::stable_sort(user.begin(), user.end(), [&](const PresetT& a, const PresetT& b) {
        return std::make_tuple(a.category != userCategory, folded(a.category), std::string_view(a.name)) <
               std::make_tuple(b.category != userCategory, folded(b.category), std::string_view(b.name));
    });
}
} // namespace detail

// The player's presets: the folder's own under `userCategory`, then one category per sub-folder (preset_files.h);
// within each by name, or by file name when `sortByName` is off.
template <typename PresetT, typename ParseFn>
inline void appendUserPresets(std::vector<PresetT>& destination, const juce::File& directory, ParseFn&& parsePreset,
                              const char* userCategory = "User", bool sortByName = true) {
    auto user = detail::readUserPresets<PresetT>(directory, parsePreset, userCategory);
    if (sortByName)
        detail::sortUserPresets(user, userCategory);
    destination.insert(destination.end(), std::make_move_iterator(user.begin()), std::make_move_iterator(user.end()));
}

// Where a product's releases before the studio's folder kept the player's presets: ~/Music/<productFolder>/Presets.
inline juce::File earlierUserPresetDirectory(const juce::String& productFolder) {
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory)
        .getChildFile(productFolder)
        .getChildFile("Presets");
}

// The player's presets from both folders, by category and name; one in the earlier folder is listed only when the
// studio folder holds none by its category and name.
template <typename PresetT, typename ParseFn>
inline void appendUserPresets(std::vector<PresetT>& destination, const juce::File& directory,
                              const juce::File& earlierDirectory, ParseFn&& parsePreset,
                              const char* userCategory = "User") {
    auto user = detail::readUserPresets<PresetT>(directory, parsePreset, userCategory);
    const auto mine = static_cast<std::ptrdiff_t>(user.size());
    for (auto& preset : detail::readUserPresets<PresetT>(earlierDirectory, parsePreset, userCategory)) {
        const auto same = [&](const PresetT& p) { return p.name == preset.name && p.category == preset.category; };
        if (std::none_of(user.begin(), user.begin() + mine, same))
            user.push_back(std::move(preset));
    }
    detail::sortUserPresets(user, userCategory);
    destination.insert(destination.end(), std::make_move_iterator(user.begin()), std::make_move_iterator(user.end()));
}

// The preset a session names, as the bank names it now: a factory preset's old name (`renamed`) is its new one,
// unless a preset of the player's has the old name.
template <typename PresetT>
inline std::string presetNameNow(const std::vector<PresetT>& presets, std::string name,
                                 std::span<const hba::core::Renamed> renamed) {
    const auto inBank = [&presets](std::string_view n) {
        return std::any_of(presets.begin(), presets.end(), [n](const PresetT& p) { return p.name == n; });
    };
    return std::string(hba::core::renamedUnlessOwned(name, renamed, inBank));
}

} // namespace hba::host
