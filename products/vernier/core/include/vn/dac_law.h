// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The converter: what Clock, Bits, mu-Law, the output filter and the preamp do, in one place the engine runs and
// the editor draws. A voice reads its source at the converter's clock, rounds each sample to the bit depth (on a
// mu-law curve when that is on), holds it until the next tick, smooths the steps with the output filter, and drives
// the analogue preamp after it.
#pragma once

#include "vn/biquad.h"
#include "vn/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace vn::dac {

inline constexpr double kMu = 255.0;
inline constexpr double kMinClockHz = 4000.0;
inline constexpr double kMaxClockHz = 48000.0;

// Rounds x (full scale +-1) to `bits` (6..24, fractional depths step smoothly between whole ones). With mu-law the
// rounding happens on the companded curve, so quiet detail keeps its steps and loud peaks get coarse ones.
inline double quantize(double x, double bits, bool muLaw) noexcept HBA_NONBLOCKING {
    const double b = std::clamp(bits, 6.0, 24.0);
    if (b >= 23.95 && !muLaw)
        return x;
    const double levels = std::exp2(b - 1.0);
    const double clipped = std::clamp(x, -1.0, 1.0);
    if (!muLaw)
        return std::round(clipped * levels) / levels;
    const double a = std::abs(clipped);
    const double c = std::log1p(kMu * a) / std::log1p(kMu);
    const double q = std::round(c * levels) / levels;
    const double back = std::expm1(q * std::log1p(kMu)) / kMu;
    return clipped < 0.0 ? -back : back;
}

// The smallest step the converter makes at full scale and near silence, in dB below full scale (what the editor
// prints beside the bit depth).
inline double stepDb(double bits, bool muLaw) noexcept HBA_NONBLOCKING {
    const double levels = std::exp2(std::clamp(bits, 6.0, 24.0) - 1.0);
    const double step = muLaw ? std::expm1(std::log1p(kMu) / levels) / kMu : 1.0 / levels;
    return 20.0 * std::log10(std::max(step, 1.0e-12));
}

// The preamp's curve: a cubic soft knee, 1.5u - 0.5u^3 inside +-1 and flat beyond (slope 1.5 at rest, 0 at the
// knee), with its two antiderivatives for second-order antialiasing.
struct PreampShaper {
    static double eval(double u) noexcept HBA_NONBLOCKING {
        if (u >= 1.0)
            return 1.0;
        if (u <= -1.0)
            return -1.0;
        return 1.5 * u - 0.5 * u * u * u;
    }
    static double ad1(double u) noexcept HBA_NONBLOCKING {
        const double a = std::abs(u);
        if (a <= 1.0) {
            const double a2 = a * a;
            return 0.75 * a2 - 0.125 * a2 * a2;
        }
        return a - 0.375;
    }
    static double ad2(double u) noexcept HBA_NONBLOCKING {
        const double a = std::abs(u);
        double v = 0.0;
        if (a <= 1.0) {
            const double a3 = a * a * a;
            v = 0.25 * a3 - 0.025 * a3 * a * a;
        } else {
            const double d = a - 1.0;
            v = 0.225 + 0.625 * d + 0.5 * d * d;
        }
        return u < 0.0 ? -v : v;
    }
};

// Preamp at `amount` (0..1): input gain, a bias that tips the curve (even harmonics), and the makeup that keeps a
// -12 dBFS sine near its own level.
struct Preamp {
    double gain = 1.0;
    double bias = 0.0;
    double makeup = 1.0;
};

inline Preamp preamp(double amount) noexcept HBA_NONBLOCKING {
    const double a = std::clamp(amount, 0.0, 1.0);
    Preamp p;
    p.gain = std::pow(10.0, (2.0 + 22.0 * a) / 20.0) / 1.5;
    p.bias = 0.18 * a;
    // A -12 dBFS sine through the curve and back: measured by the level test, so turning Preamp up changes the
    // tone more than the loudness.
    const double probe = 0.25 * p.gain;
    const double out = PreampShaper::eval(std::min(probe, 1.0));
    p.makeup = 0.25 / std::max(out, 1.0e-6);
    return p;
}

// The static curve as drawn (input to output, the bias's offset taken back out).
inline double preampTransfer(double x, double amount) noexcept HBA_NONBLOCKING {
    const auto p = preamp(amount);
    return (PreampShaper::eval(p.gain * x + p.bias) - PreampShaper::eval(p.bias)) * p.makeup;
}

// The output filter's corner for a clock: the Butterworth sits just under the clock's Nyquist (four poles), the
// warm one lower with two gentle poles, Raw has none.
inline double reconCutoffHz(Recon recon, double clockHz) noexcept HBA_NONBLOCKING {
    const double clock = std::clamp(clockHz, kMinClockHz, kMaxClockHz);
    return recon == Recon::warm ? 0.30 * clock : 0.45 * clock;
}

// Where the corner sits at the voices' rate `fs`: below their own Nyquist too.
inline double reconCornerHz(Recon recon, double clockHz, double fs) noexcept HBA_NONBLOCKING {
    return std::min(reconCutoffHz(recon, clockHz), 0.45 * fs);
}

inline constexpr double kWarmQ = 0.62;

// The output filter as sections at the voices' rate `fs`: the Butterworth is two (Q 0.541 and 1.307), the warm
// one a single gentle pole pair, Raw none. Its corner stays below the voices' own Nyquist.
struct ReconDesign {
    Biquad sections[2]{};
    int count = 0;
};

inline ReconDesign reconDesign(Recon recon, double clockHz, double fs) noexcept HBA_NONBLOCKING {
    ReconDesign d;
    if (recon == Recon::raw)
        return d;
    const double hz = reconCornerHz(recon, clockHz, fs);
    if (recon == Recon::warm) {
        d.sections[0] = lowpassBiquad(hz, kWarmQ, fs);
        d.count = 1;
        return d;
    }
    d.sections[0] = lowpassBiquad(hz, 0.5411961001461970, fs);
    d.sections[1] = lowpassBiquad(hz, 1.3065629648763766, fs);
    d.count = 2;
    return d;
}

inline double reconMagnitude(const ReconDesign& d, double hz, double fs) noexcept HBA_NONBLOCKING {
    const double w = 6.283185307179586 * std::clamp(hz, 0.0, 0.5 * fs) / std::max(fs, 1000.0);
    double g = 1.0;
    for (int i = 0; i < d.count; ++i)
        g *= biquadMagnitude(d.sections[i], w);
    return g;
}

} // namespace vn::dac
