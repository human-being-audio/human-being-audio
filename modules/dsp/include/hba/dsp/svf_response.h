// SPDX-License-Identifier: GPL-3.0-or-later
// What a TPT state-variable filter, an LR4 split (two Butterworth SVFs in series) and a first-order tilt play, read
// as analogue prototypes at the bilinear frequency ratio: a display that draws these draws what the engine plays,
// Nyquist included. Not for the audio thread.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/tilt.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace hba::dsp::response {

// Where an analogue prototype must be read so it equals a bilinear (TPT) filter at `cutoff` exactly: the digital
// filter at `hz` is the prototype at this ratio to its cutoff, both pre-warped by tan. The cutoff is kept under
// Nyquist and the rate at 8 kHz or more, as the engines keep them.
inline double bilinearRatio(double hz, double cutoff, double sampleRate) noexcept HBA_NONBLOCKING {
    const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
    const double nyq = 0.499999 * sr;
    const double fc = std::clamp(cutoff, 1.0e-3, 0.49 * sr);
    return std::tan(kPi * std::min(hz, nyq) / sr) / std::tan(kPi * fc / sr);
}

// A TPT state-variable filter's outputs: its analogue prototype at s, damped by k.
struct SvfPrototype {
    std::complex<double> s, den;
    double k;

    SvfPrototype(std::complex<double> at, double damping) noexcept
        : s(at), den(at * at + damping * at + 1.0), k(damping) {}
    std::complex<double> low() const noexcept { return 1.0 / den; }
    std::complex<double> high() const noexcept { return (s * s) / den; }
    std::complex<double> band() const noexcept { return (k * s) / den; }
    std::complex<double> notch() const noexcept { return (s * s + 1.0) / den; }
    std::complex<double> allpass() const noexcept { return (s * s - k * s + 1.0) / den; }
};

inline SvfPrototype svfAt(double hz, double cutoff, double q, double sr) noexcept {
    return {{0.0, bilinearRatio(hz, cutoff, sr)}, 1.0 / std::max(q, 1.0e-6)};
}

inline std::complex<double> svfLp(double hz, double cutoff, double q, double sr) noexcept {
    return svfAt(hz, cutoff, q, sr).low();
}
inline std::complex<double> svfHp(double hz, double cutoff, double q, double sr) noexcept {
    return svfAt(hz, cutoff, q, sr).high();
}
inline std::complex<double> svfBp(double hz, double cutoff, double q, double sr) noexcept {
    return svfAt(hz, cutoff, q, sr).band();
}
inline std::complex<double> svfNotch(double hz, double cutoff, double q, double sr) noexcept {
    return svfAt(hz, cutoff, q, sr).notch();
}
inline std::complex<double> svfAllpass(double hz, double cutoff, double q, double sr) noexcept {
    return svfAt(hz, cutoff, q, sr).allpass();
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

// What hba::dsp::TiltCoefs and TiltState (tilt.h) play.
inline std::complex<double> tiltResponse(double hz, double tiltDb, double sr) noexcept {
    const double db = std::clamp(tiltDb, -12.0, 12.0);
    const double a = dbToGain(0.5 * db);
    const double r = bilinearRatio(hz, std::min(kTiltPivotHz, 0.45 * std::max(sr, 8000.0)), sr);
    const std::complex<double> s(0.0, r);
    return (1.0 + a * s) / (a + s);
}

} // namespace hba::dsp::response
