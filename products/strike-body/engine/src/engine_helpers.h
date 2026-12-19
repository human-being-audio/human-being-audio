// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/nonblocking.h>

#include <cmath>

namespace sb::detail {

inline double semitoneRatio(double st) noexcept HBA_NONBLOCKING { return std::pow(2.0, st / 12.0); }

} // namespace sb::detail
