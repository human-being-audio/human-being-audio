// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What HBA-2X9 renamed, by what its presets, sessions and favourites saved before.
#pragma once

#include <hba/core/renamed_name.h>

#include <array>

namespace vl {

inline constexpr std::array<hba::core::Renamed, 9> kRenamedLabels{{
    {"HyperSaw", "Saw Stack"},
    {"HyperPulse", "Pulse Stack"},
    {"Rate+Follow", "Key Crush"},
    {"Mint Drive", "Bright Drive"},
    {"Curry Drive", "Mid Drive"},
    {"Saffron Fuzz", "Scoop Fuzz"},
    {"Onion Bite", "Octave Fuzz"},
    {"Chili Metal", "Metal Fuzz"},
    {"Analog Boost", "Sub Boost"},
}};

inline constexpr std::array<hba::core::Renamed, 4> kRenamedPresets{{
    {"HyperSaw Cathedral", "Saw Stack Cathedral"},
    {"HyperPulse Reese Wall", "Pulse Stack Reese Wall"},
    {"Chili Stomp Reese", "Fuzz Stomp Reese"},
    {"Curry Screamer Acid", "Mid Drive Acid"},
}};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 4> kRenamedFavourites{{
    {"Leads/HyperSaw Cathedral", "Leads/Saw Stack Cathedral"},
    {"Reese/HyperPulse Reese Wall", "Reese/Pulse Stack Reese Wall"},
    {"Reese/Chili Stomp Reese", "Reese/Fuzz Stomp Reese"},
    {"Acid/Curry Screamer Acid", "Acid/Mid Drive Acid"},
}};

} // namespace vl
