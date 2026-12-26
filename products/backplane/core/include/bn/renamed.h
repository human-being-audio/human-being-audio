// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Backplane renamed, by what its presets, sessions and favourites saved before.
#pragma once

#include <hba/core/renamed_name.h>

#include <array>

namespace bn {

inline constexpr std::array<hba::core::Renamed, 2> kRenamedLabels{{
    {"Spice ADAA2", "Pedal Drive"},
    {"Rate+Follow", "Key Crush"},
}};

inline constexpr std::array<hba::core::Renamed, 2> kRenamedPresets{{
    {"Buchla Reese Splitter", "West Fold Reese Splitter"},
    {"Amen Transient Scalpel", "Break Transient Scalpel"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 2> kRenamedFavourites{{
    {"Neuro Bass/Buchla Reese Splitter", "Neuro Bass/West Fold Reese Splitter"},
    {"Breakbeat & Drums/Amen Transient Scalpel", "Breakbeat & Drums/Break Transient Scalpel"},
}};

} // namespace bn
