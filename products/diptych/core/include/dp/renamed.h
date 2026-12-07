// SPDX-License-Identifier: AGPL-3.0-or-later
// The filter models' names the studio's catalogue (hba/dsp/filter.h) changed, by what Diptych's presets saved
// before.
#pragma once

#include <hba/core/preset_json.h>

#include <array>

namespace dp {

inline constexpr std::array<hba::core::Renamed, 1> kRenamedLabels{{{"MS-20", "Sallen-Key"}}};

} // namespace dp
