// SPDX-License-Identifier: GPL-3.0-or-later
// The names a release changed. Apart from preset_json.h so that a product's own list of them does not bring the JSON
// library into every file that reads the list.
#pragma once

#include <span>
#include <string_view>

namespace hba::core {

// A name a release changed (a choice's label, a factory preset's name, a favourite's key): what a preset,
// session or library saved as `was` loads as `is`. Each product lists its own; one that renamed nothing has none.
struct Renamed {
    std::string_view was;
    std::string_view is;
};

// `name` as it reads now.
constexpr std::string_view renamedTo(std::string_view name, std::span<const Renamed> renamed) noexcept {
    for (const Renamed& r : renamed)
        if (r.was == name)
            return r.is;
    return name;
}

// `name` as it reads now, unless `owned(name)`: a release renames its own presets, never one of the player's that
// has the old name.
template <typename Owned>
constexpr std::string_view renamedUnlessOwned(std::string_view name, std::span<const Renamed> renamed, Owned&& owned) {
    return owned(name) ? name : renamedTo(name, renamed);
}

} // namespace hba::core
