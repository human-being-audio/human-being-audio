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

struct DriveMakeup {
    double inGain = 1.0;
    double outGain = 1.0;
};

// Constant-perceived-loudness exponential drive and reciprocal makeup pair:
//   inGain  = exp(d * driveSpan)
//   outGain = exp(-d * driveSpan * makeupRatio)
// where d is drive01 clamped to 0..1 (non-finite reads 0).
inline DriveMakeup reciprocalDriveMakeup(double drive01, double driveSpan = 2.25,
                                         double makeupRatio = 0.55) noexcept HBA_NONBLOCKING {
    const double d = std::isfinite(drive01) ? std::clamp(drive01, 0.0, 1.0) : 0.0;
    return {std::exp(d * driveSpan), std::exp(-d * driveSpan * makeupRatio)};
}
} // namespace hba::dsp
