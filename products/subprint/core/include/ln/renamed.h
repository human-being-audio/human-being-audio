// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Subprint renamed, by what its presets, sessions and favourites saved before.
#pragma once

#include <hba/core/renamed_name.h>

#include <array>

namespace ln {

inline constexpr std::array<hba::core::Renamed, 6> kRenamedLabels{{
    {"Buchla", "West Fold"},
    {"Virus Grain", "Formant Grain"},
    {"HyperSaw", "Saw Stack"},
    {"Curry", "Mid Drive"},
    {"Chili", "Metal Fuzz"},
    {"Rate+Follow", "Key Crush"},
}};

inline constexpr std::array<hba::core::Renamed, 3> kRenamedPresets{{
    {"Buchla Iron Fang", "West Fold Iron Fang"},
    {"HyperSaw Chili", "Saw Stack Fuzz"},
    {"Rate+Follow Viper", "Key Crush Viper"},
}};

// Favourites by "Category/Name": the Virus category is now Digital.
inline constexpr std::array<hba::core::Renamed, 7> kRenamedFavourites{{
    {"Neuro/Buchla Iron Fang", "Neuro/West Fold Iron Fang"},
    {"Virus/HyperSaw Chili", "Digital/Saw Stack Fuzz"},
    {"Virus/Grain Formant Bass", "Digital/Grain Formant Bass"},
    {"Virus/TZFM Mercury Whip", "Digital/TZFM Mercury Whip"},
    {"Virus/Rate+Follow Viper", "Digital/Key Crush Viper"},
    {"Virus/Soft Sync Velvet", "Digital/Soft Sync Velvet"},
    {"Virus/Grain Choir Poly", "Digital/Grain Choir Poly"},
}};

} // namespace ln
