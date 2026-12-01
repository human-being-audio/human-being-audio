// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <cmath>

namespace sb::detail {

inline double semitoneRatio(double st) noexcept HBA_NONBLOCKING { return std::pow(2.0, st / 12.0); }

} // namespace sb::detail
