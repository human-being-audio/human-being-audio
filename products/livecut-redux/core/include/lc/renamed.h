// SPDX-License-Identifier: GPL-3.0-or-later
// The factory presets Livecut Redux renamed, by what its sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace lc {

inline constexpr std::array<hba::core::Renamed, 1> kRenamedPresets{{{"Squarepusher Fill", "Jungle Fill"}}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 1> kRenamedFavourites{{
    {"Jungle/Squarepusher Fill", "Jungle/Jungle Fill"},
}};

} // namespace lc
