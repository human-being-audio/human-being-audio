// SPDX-License-Identifier: GPL-3.0-or-later
// The host preset menu's structure (hba/host/plugin_editor.h): one submenu per category, then Save and Copy A/B
// entries; and which preset it ticks, the one the top bar numbers.
#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string_view>
#include <vector>

namespace hba::ui {

inline constexpr const char* kSaveUserPresetLabel = "Save User Preset...";

inline constexpr const char* copyABMenuLabel(bool isSlotB) noexcept {
    return isSlotB ? "Copy B to A (Shift+Enter on A/B)" : "Copy A to B (Shift+Enter on A/B)";
}

// Where the preset the session names is in `presets`; -1 when it is none of them. Two can share a name: the one picked
// is meant while it still has that name (a session loaded or an Undo names another without a pick), else the first.
template <typename Presets> int shownPreset(const Presets& presets, std::string_view name, int picked) {
    const auto named = [name](const auto& preset) { return preset.name == name; };
    if (picked >= 0 && picked < std::ssize(presets) && named(presets[static_cast<std::size_t>(picked)]))
        return picked;
    const auto first = std::find_if(std::begin(presets), std::end(presets), named);
    return first == std::end(presets) ? -1 : static_cast<int>(first - std::begin(presets));
}

// Where the preset a menu showed at `index` is now: the bank can be read again while the menu is open (a file saved by
// another editor), and every index after a new one moves. -1 when it has gone.
template <typename Presets> int presetStill(const Presets& shown, const Presets& now, int index) {
    if (index < 0 || index >= std::ssize(shown))
        return -1;
    const auto& wanted = shown[static_cast<std::size_t>(index)];
    const auto same = [&wanted](const auto& p) { return p.name == wanted.name && p.category == wanted.category; };
    if (index < std::ssize(now) && same(now[static_cast<std::size_t>(index)]))
        return index;
    const auto first = std::find_if(std::begin(now), std::end(now), same);
    return first == std::end(now) ? -1 : static_cast<int>(first - std::begin(now));
}

// Calls onGroup(category, indices) once for each category, `indices` being where its presets sit in `presets`, in that
// order. The categories come in the order the bank first names them, as the library's tabs do (kit/library.h): a bank
// may interleave them so its arrows and its All tab show their variety early.
template <typename Presets, typename OnGroup> void forEachPresetGroup(const Presets& presets, OnGroup&& onGroup) {
    std::vector<std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < std::size(presets); ++i) {
        const auto group = std::find_if(groups.begin(), groups.end(), [&](const auto& indices) {
            return presets[indices.front()].category == presets[i].category;
        });
        if (group == groups.end())
            groups.push_back({i});
        else
            group->push_back(i);
    }
    for (const auto& indices : groups)
        onGroup(presets[indices.front()].category, indices);
}

} // namespace hba::ui
