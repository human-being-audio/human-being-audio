// The labels Tract Form renamed, by what its presets saved before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace tf {

inline constexpr std::array<hba::core::Renamed, 2> kRenamedLabels{{
    {"Buchla", "West Fold"},
    {"MS-20", "Sallen-Key"},
}};

} // namespace tf
