// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Peak Mantle renamed or took out, by what its sessions and favourites saved before.
#pragma once

#include <hba/core/renamed_name.h>

#include <array>
#include <string_view>

namespace cr {

// Latency's choices, whose sample counts were true at one rate only.
inline constexpr std::array<hba::core::Renamed, 2> kRenamedLabels{{
    {"Direct (0 smp)", "Direct"},
    {"Precision (256 smp)", "Precision"},
}};

inline constexpr std::array<hba::core::Renamed, 2> kRenamedPresets{{
    {"Direct Bass", "Bass Tracking"},
    {"Direct Monitor", "Monitor Mix"},
}};

// Parameters taken out, by key: a session drops them as it loads, a preset ignores them.
inline constexpr std::array<std::string_view, 1> kRetiredParams{"peerBus"};

// Favourites by "Category/Name".
inline constexpr std::array<hba::core::Renamed, 2> kRenamedFavourites{{
    {"Bass / OTT/Direct Bass", "Bass / OTT/Bass Tracking"},
    {"Master/Direct Monitor", "Master/Monitor Mix"},
}};

} // namespace cr
