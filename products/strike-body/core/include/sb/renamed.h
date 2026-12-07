// SPDX-License-Identifier: AGPL-3.0-or-later
// What Strike Body renamed, by what its presets, sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace sb {

inline constexpr std::array<hba::core::Renamed, 2> kRenamedLabels{{
    {"Buchla", "West Fold"},
    {"Warm 909", "Warm Analog"},
}};

inline constexpr std::array<hba::core::Renamed, 2> kRenamedPresets{{
    {"Mefjus Steel Snap", "Steel Snap"},
    {"Hyperpop SOPHIE Slap", "Hyperpop Slap"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 2> kRenamedFavourites{{
    {"Snare/Mefjus Steel Snap", "Snare/Steel Snap"},
    {"Clap & Slap/Hyperpop SOPHIE Slap", "Clap & Slap/Hyperpop Slap"},
}};

} // namespace sb
