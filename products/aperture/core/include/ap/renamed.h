// SPDX-License-Identifier: AGPL-3.0-or-later
// What Aperture renamed, by what its sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace ap {

inline constexpr std::array<hba::core::Renamed, 2> kRenamedPresets{{
    {"Burial Fishbone", "Fishbone"},
    {"Photek Rim Gate", "Rim Gate"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 2> kRenamedFavourites{{
    {"Suction/Burial Fishbone", "Suction/Fishbone"},
    {"Suction/Photek Rim Gate", "Suction/Rim Gate"},
}};

} // namespace ap
