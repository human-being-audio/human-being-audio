// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The filter models' names the studio's catalogue (hba/dsp/filter.h) changed, by what Diptych's presets saved
// before.
#pragma once

#include <hba/core/renamed_name.h>

#include <array>

namespace dp {

inline constexpr std::array<hba::core::Renamed, 1> kRenamedLabels{{{"MS-20", "Sallen-Key"}}};

} // namespace dp
