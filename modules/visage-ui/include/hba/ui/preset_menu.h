// SPDX-License-Identifier: GPL-3.0-or-later
// The host preset menu's structure (hba/host/plugin_editor.h): one submenu per category, then Save and Copy A/B
// entries.
#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <vector>

namespace hba::ui {

inline constexpr const char* kSaveUserPresetLabel = "Save User Preset...";

inline constexpr const char* copyABMenuLabel(bool isSlotB) noexcept {
    return isSlotB ? "Copy B to A (Shift+Enter on A/B)" : "Copy A to B (Shift+Enter on A/B)";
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
