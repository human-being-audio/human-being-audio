// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One second-order section, shared by the z-plane filter and the converter's output filter, and what it plays at a
// frequency: the editor draws this and the truth tests measure the engine against it.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <cmath>

namespace vn {

// H(z) = (b0 + b1 z^-1 + b2 z^-2) / (1 + a1 z^-1 + a2 z^-2)
struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

// |H| at angle w (radians per sample).
inline double biquadMagnitude(const Biquad& q, double w) noexcept HBA_NONBLOCKING {
    const double c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2.0 * w), s2 = std::sin(2.0 * w);
    const double nr = q.b0 + q.b1 * c1 + q.b2 * c2, ni = -(q.b1 * s1 + q.b2 * s2);
    const double dr = 1.0 + q.a1 * c1 + q.a2 * c2, di = -(q.a1 * s1 + q.a2 * s2);
    const double den = std::sqrt(dr * dr + di * di);
    return den > 1.0e-300 ? std::sqrt(nr * nr + ni * ni) / den : 0.0;
}

// A low-pass section at `hz` with quality `q`: the analogue prototype through the bilinear transform, warped so
// the corner lands exactly at `hz`.
inline Biquad lowpassBiquad(double hz, double q, double fs) noexcept HBA_NONBLOCKING {
    const double sr = fs > 1000.0 ? fs : 1000.0;
    const double f = hz < 0.49 * sr ? (hz > 1.0 ? hz : 1.0) : 0.49 * sr;
    const double w0 = 6.283185307179586 * f / sr;
    const double c = std::cos(w0), alpha = std::sin(w0) / (2.0 * q);
    const double a0 = 1.0 + alpha;
    Biquad b;
    b.b0 = 0.5 * (1.0 - c) / a0;
    b.b1 = (1.0 - c) / a0;
    b.b2 = b.b0;
    b.a1 = -2.0 * c / a0;
    b.a2 = (1.0 - alpha) / a0;
    return b;
}

// Direct form I: the coefficients may move every sample without the state jumping.
struct BiquadState {
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    void reset() noexcept HBA_NONBLOCKING { x1 = x2 = y1 = y2 = 0.0; }
    double process(const Biquad& q, double x) noexcept HBA_NONBLOCKING {
        const double y = q.b0 * x + q.b1 * x1 + q.b2 * x2 - q.a1 * y1 - q.a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
};

} // namespace vn
