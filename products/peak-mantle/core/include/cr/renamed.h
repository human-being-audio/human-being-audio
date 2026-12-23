// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Peak Mantle renamed, by what its sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace cr {

inline constexpr std::array<hba::core::Renamed, 2> kRenamedPresets{{
    {"Direct Bass", "Bass Tracking"},
    {"Direct Monitor", "Monitor Mix"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 2> kRenamedFavourites{{
    {"Bass / OTT/Direct Bass", "Bass / OTT/Bass Tracking"},
    {"Master/Direct Monitor", "Master/Monitor Mix"},
}};

} // namespace cr
