// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Lumenverb renamed, by what its sessions and favourites saved before.
#pragma once

#include <hba/core/renamed_name.h>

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
