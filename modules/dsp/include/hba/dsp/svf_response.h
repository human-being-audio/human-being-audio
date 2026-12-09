// SPDX-License-Identifier: GPL-3.0-or-later
// What a TPT state-variable filter, an LR4 split (two Butterworth SVFs in series) and a first-order tilt play, read
// as analogue prototypes at the bilinear frequency ratio: a display that draws these draws what the engine plays,
// Nyquist included. Not for the audio thread except TiltCoefs and TiltState, which are the tilt itself.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace hba::dsp::response {

// Where the prototype must be read so it equals a bilinear filter at `cutoff`: both frequencies pre-warped by tan.
// Unlike probe::bilinearRatio, it keeps the cutoff under Nyquist and the rate at 8 kHz or more, as the engines do.
inline double bilinearRatio(double hz, double cutoff, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
    const double nyq = 0.499999 * sr;
    const double fc = std::clamp(cutoff, 1.0e-3, 0.49 * sr);
    return std::tan(kPi * std::min(hz, nyq) / sr) / std::tan(kPi * fc / sr);
}

inline std::complex<double> svfLp(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return 1.0 / (s * s + k * s + 1.0);
}

inline std::complex<double> svfHp(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (s * s) / (s * s + k * s + 1.0);
}

inline std::complex<double> svfBp(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (k * s) / (s * s + k * s + 1.0);
}

inline std::complex<double> svfNotch(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (s * s + 1.0) / (s * s + k * s + 1.0);
}

inline std::complex<double> svfAllpass(double hz, double cutoff, double q, double sr) noexcept {
    const double r = bilinearRatio(hz, cutoff, sr);
    const std::complex<double> s(0.0, r);
    const double k = 1.0 / std::max(q, 1.0e-6);
    return (s * s - k * s + 1.0) / (s * s + k * s + 1.0);
}

// hba::dsp::Lr4Split's two halves.
inline std::complex<double> lr4Lp(double hz, double splitHz, double sr) noexcept {
    const auto h = svfLp(hz, splitHz, kButterworthQ, sr);
    return h * h;
}

inline std::complex<double> lr4Hp(double hz, double splitHz, double sr) noexcept {
    const auto h = svfHp(hz, splitHz, kButterworthQ, sr);
    return h * h;
}

// A first-order TPT tilt pivoted at 1 kHz: 0 dB there, +/- half of tiltDb at the extremes.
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

inline std::complex<double> tiltResponse(double hz, double tiltDb, double sr) noexcept {
    const double db = std::clamp(tiltDb, -12.0, 12.0);
    const double a = dbToGain(0.5 * db);
    const double r = bilinearRatio(hz, std::min(kTiltPivotHz, 0.45 * std::max(sr, 8000.0)), sr);
    const std::complex<double> s(0.0, r);
    return (1.0 + a * s) / (a + s);
}

} // namespace hba::dsp::response
