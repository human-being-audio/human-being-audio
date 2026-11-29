// SPDX-License-Identifier: GPL-3.0-or-later
// Shared preset-menu structure for the Visage top-bar menu (hba/ui/top_bar.h) and the JUCE host
// menu (hba/host/plugin_editor.h): one submenu per category run, then Save and Copy A/B entries.
// Dependency-free so both menu toolkits can use it; each keeps its own item-id scheme.
#pragma once

#include <cstddef>
#include <iterator>

namespace hba::ui {

inline constexpr const char* kSaveUserPresetLabel = "Save User Preset...";

inline constexpr const char* copyABMenuLabel(bool isSlotB) noexcept {
    return isSlotB ? "Copy B to A (Shift+Enter on A/B)" : "Copy A to B (Shift+Enter on A/B)";
}

// Calls onGroup(category, first, last) for every run of consecutive presets sharing a `category`,
// where [first, last) indexes `presets`. Banks are sorted by category, so each run is one submenu.
template <typename Presets, typename OnGroup> void forEachPresetGroup(const Presets& presets, OnGroup&& onGroup) {
    const std::size_t count = std::size(presets);
    std::size_t first = 0;
    while (first < count) {
        const auto& category = presets[first].category;
        std::size_t last = first + 1;
        while (last < count && presets[last].category == category)
            ++last;
        onGroup(category, first, last);
        first = last;
    }
}

} // namespace hba::ui
