// SPDX-License-Identifier: GPL-3.0-or-later
// Amplitude gain <-> decibel conversions.
#pragma once
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace hba::dsp {
// Amplitude gain. No noise floor or clipping: callers own their level policy.
inline double dbToGain(double db) noexcept HBA_NONBLOCKING { return std::pow(10.0, db / 20.0); }

// Decibels of an amplitude gain; gains at or below 1e-30 (including 0 and negatives) read -600 dB.
inline double gainToDb(double gain) noexcept HBA_NONBLOCKING { return 20.0 * std::log10(std::max(gain, 1e-30)); }
} // namespace hba::dsp
