// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Strike Body renamed, by what its presets, sessions and favourites saved before.
#pragma once

#include <hba/core/renamed_name.h>

#include <array>

namespace sb {

inline constexpr std::array<hba::core::Renamed, 2> kRenamedLabels{{
    {"Buchla", "West Fold"},
    {"Warm 909", "Warm Sine"},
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
