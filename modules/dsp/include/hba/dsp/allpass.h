// SPDX-License-Identifier: GPL-3.0-or-later
// Exact flat-magnitude matched 1st-order allpass pair for transient phase dispersion.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace hba::dsp {

// The coefficient c of a 1st-order allpass (-c + z^-1) / (1 - c z^-1) that turns `hz` by 90 degrees. The corner keeps
// to 20 Hz..0.46x the rate, which holds |c| under 1 at every rate.
inline double allpassCoef(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    if (!(sampleRate > 0.0) || !std::isfinite(hz) || !std::isfinite(sampleRate))
        return 0.0;
    const double maxHz = 0.46 * sampleRate;
    const double t = std::tan(kPi * std::clamp(hz, std::min(20.0, maxHz), maxHz) / sampleRate);
    return (1.0 - t) / (1.0 + t);
}

// Matched 1st-order allpass pair: H(z) = [(-c + z^-1) / (1 - c * z^-1)]^2.
// Exact |H(e^jw)| == 1.000 at all frequencies, +1 at DC and +1 at Nyquist.
struct AllpassPair {
    double z1 = 0.0;
    double z2 = 0.0;
    double c = 0.0;

    void reset() noexcept HBA_NONBLOCKING { z1 = z2 = 0.0; }

    void setFreq(double hz, double sampleRate) noexcept HBA_NONBLOCKING { c = allpassCoef(hz, sampleRate); }

    double process(double x) noexcept HBA_NONBLOCKING {
        const double y1 = -c * x + z1;
        z1 = x + c * y1;
        const double y2 = -c * y1 + z2;
        z2 = y1 + c * y2;
        return y2;
    }
};

} // namespace hba::dsp
