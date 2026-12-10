// SPDX-License-Identifier: GPL-3.0-or-later
// A first-order TPT tilt pivoted at 1 kHz: 0 dB there, +/- half of tiltDb at the extremes. response::tiltResponse
// (svf_response.h) is what it plays.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace hba::dsp {

inline constexpr double kTiltPivotHz = 1000.0;

struct TiltCoefs {
    double g = 0.0;
    double lowGain = 1.0;
    double highGain = 1.0;

    static TiltCoefs make(double tiltDb, double sampleRate) noexcept HBA_NONBLOCKING {
        const double sr = std::max(sampleRate, 8000.0);
        const double db = std::clamp(tiltDb, -12.0, 12.0);
        const double a = dbToGain(0.5 * db);
        const double gPivot = std::tan(kPi * std::min(kTiltPivotHz, 0.45 * sr) / sr);
        const double gEff = gPivot * std::max(a, 1.0e-6);
        TiltCoefs out{};
        out.g = gEff / (1.0 + gEff);
        out.lowGain = 1.0 / std::max(a, 1.0e-6);
        out.highGain = a;
        return out;
    }
};

struct TiltState {
    double s = 0.0;

    void reset() noexcept HBA_NONBLOCKING { s = 0.0; }

    double process(const TiltCoefs& c, double x) noexcept HBA_NONBLOCKING {
        const double v = (x - s) * c.g;
        const double lp = v + s;
        s = lp + v;
        const double hp = x - lp;
        return c.lowGain * lp + c.highGain * hp;
    }
};

} // namespace hba::dsp
