// SPDX-License-Identifier: AGPL-3.0-or-later
// What Bench renamed, by what its presets, sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace bn {

inline constexpr std::array<hba::core::Renamed, 2> kRenamedLabels{{
    {"Spice ADAA2", "Pedal Drive"},
    {"Rate+Follow", "Key Crush"},
}};

inline constexpr std::array<hba::core::Renamed, 1> kRenamedPresets{
    {{"Buchla Reese Splitter", "West Fold Reese Splitter"}}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 1> kRenamedFavourites{{
    {"Neuro Bass/Buchla Reese Splitter", "Neuro Bass/West Fold Reese Splitter"},
}};

} // namespace bn
