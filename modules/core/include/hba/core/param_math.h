// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace hba::core {

inline float clampParam(float real, float low, float high, float def, bool isContinuous) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(real))
        return def;
    if (!(low <= high))
        return std::isfinite(def) ? def : low;
    const float clamped = std::clamp(real, low, high);
    return isContinuous ? clamped : std::round(clamped);
}

// skew == 0.0f selects logarithmic mapping; otherwise real = low + span * norm^skew. Both directions work in double and
// round once, so each is the other's inverse to within the last bit: a value a host saves comes back as itself
// (hba::host::withRoundTripSnap settles the rest). In float, 1/skew alone is off enough to drift every round trip.
inline float toNormalisedLogSkew(float real, float low, float high, float def, float skew,
                                 bool isContinuous) noexcept HBA_NONBLOCKING {
    const double value = clampParam(real, low, high, def, isContinuous);
    const double span = static_cast<double>(high) - low;
    if (span <= 0.0)
        return 0.0f;
    if (isContinuous && skew == 0.0f && low > 0.0f && high > low)
        return static_cast<float>(
            std::clamp(std::log(value / low) / std::log(static_cast<double>(high) / low), 0.0, 1.0));
    const double linear = std::clamp((value - low) / span, 0.0, 1.0);
    if (!isContinuous || !std::isfinite(skew) || skew <= 0.0f || skew == 1.0f)
        return static_cast<float>(linear);
    return static_cast<float>(std::pow(linear, 1.0 / skew));
}

inline float fromNormalisedLogSkew(float norm, float low, float high, float def, float skew,
                                   bool isContinuous) noexcept HBA_NONBLOCKING {
    const double n = std::clamp(std::isfinite(norm) ? norm : 0.0f, 0.0f, 1.0f);
    double real = low;
    if (isContinuous && skew == 0.0f && low > 0.0f && high > low)
        real = low * std::pow(static_cast<double>(high) / low, n);
    else {
        const bool usePow = isContinuous && std::isfinite(skew) && skew > 0.0f && skew != 1.0f;
        real = low + (static_cast<double>(high) - low) * (usePow ? std::pow(n, static_cast<double>(skew)) : n);
    }
    return clampParam(static_cast<float>(real), low, high, def, isContinuous);
}

} // namespace hba::core
