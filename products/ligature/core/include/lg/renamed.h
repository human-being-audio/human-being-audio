// SPDX-License-Identifier: AGPL-3.0-or-later
// What Ligature renamed, by what its sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace lg {

inline constexpr std::array<hba::core::Renamed, 1> kRenamedPresets{{
    {"Neo-Soul — Warm Rhodes", "Neo-Soul — Warm Tines"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 1> kRenamedFavourites{{
    {"Essentials/Neo-Soul — Warm Rhodes", "Essentials/Neo-Soul — Warm Tines"},
}};

} // namespace lg
