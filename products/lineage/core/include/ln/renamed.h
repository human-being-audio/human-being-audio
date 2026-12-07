// SPDX-License-Identifier: AGPL-3.0-or-later
// What Lineage renamed, by what its presets, sessions and favourites saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace ln {

inline constexpr std::array<hba::core::Renamed, 2> kRenamedLabels{{
    {"Buchla", "West Fold"},
    {"Virus Grain", "Formant Grain"},
}};

inline constexpr std::array<hba::core::Renamed, 1> kRenamedPresets{{{"Buchla Iron Fang", "West Fold Iron Fang"}}};

// Favourites by "Category/Name": the Virus category is now Digital.
inline constexpr std::array<hba::core::Renamed, 7> kRenamedFavourites{{
    {"Neuro/Buchla Iron Fang", "Neuro/West Fold Iron Fang"},
    {"Virus/HyperSaw Chili", "Digital/HyperSaw Chili"},
    {"Virus/Grain Formant Bass", "Digital/Grain Formant Bass"},
    {"Virus/TZFM Mercury Whip", "Digital/TZFM Mercury Whip"},
    {"Virus/Rate+Follow Viper", "Digital/Rate+Follow Viper"},
    {"Virus/Soft Sync Velvet", "Digital/Soft Sync Velvet"},
    {"Virus/Grain Choir Poly", "Digital/Grain Choir Poly"},
}};

} // namespace ln
