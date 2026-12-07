// SPDX-License-Identifier: AGPL-3.0-or-later
// What Pole Field renamed, by what its presets, sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace pf {

inline constexpr std::array<hba::core::Renamed, 1> kRenamedLabels{{{"Buchla", "West Fold"}}};

inline constexpr std::array<hba::core::Renamed, 3> kRenamedPresets{{
    {"Buchla Serpent", "West Fold Serpent"},
    {"Pitch FM Vocaloid", "Pitch FM Vowels"},
    {"Amen Mangler", "Break Mangler"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 3> kRenamedFavourites{{
    {"Neuro/Buchla Serpent", "Neuro/West Fold Serpent"},
    {"Env & FM/Pitch FM Vocaloid", "Env & FM/Pitch FM Vowels"},
    {"Breaks/Amen Mangler", "Breaks/Break Mangler"},
}};

} // namespace pf
