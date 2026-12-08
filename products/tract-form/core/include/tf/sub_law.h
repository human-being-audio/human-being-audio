// SPDX-License-Identifier: AGPL-3.0-or-later
// The sub as one law with two readers: the engine runs it (engine/src/engine.cpp, the sub oscillator, and its
// LR4 low-pass at the split) and the Sub page's FIT draws it (ui/src/graph_curves.cpp);
// tests/engine/PictureTruthTests.cpp holds the two together.
//
// The sub is the master's phase run ahead by Fit and by what its LR4 low-pass (two TPT Butterworth
// sections at the split, at the host's rate) takes away at f0, so that at Fit 0 its fundamental leaves the
// low-pass in phase with the master. Sub Warmth adds phase-locked 2nd and 3rd harmonics before the
// low-pass, growing faster than linearly with the control so low settings stay close to a pure sine:
//   (sin p + a2 sin 2p + a3 sin 3p) / (1 + a2),  a2 = 0.24 w + 0.14 w^2,  a3 = 0.14 w + 0.08 w^2.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <cmath>

namespace tf {

// Sub Warmth's 2nd and 3rd harmonics, before the 1 / (1 + a2) that keeps the peak in place.
struct SubWarmth {
    double second = 0.0, third = 0.0;
};
inline SubWarmth subWarmthHarmonics(double warmth) noexcept HBA_NONBLOCKING {
    const double sw = warmth;
    return {0.24 * sw + 0.14 * sw * sw, 0.14 * sw + 0.08 * sw * sw};
}

// The sub oscillator at phase `p` (radians) for Sub Warmth `sw`.
inline double subWave(double p, double sw) noexcept HBA_NONBLOCKING {
    const double s1 = std::sin(p);
    if (sw <= 1.0e-5)
        return s1;
    const double c1 = std::cos(p);
    const double s2 = 2.0 * s1 * c1;
    const double s3 = s1 * (3.0 - 4.0 * s1 * s1);
    const double sw2 = 0.24 * sw + 0.14 * sw * sw;
    const double sw3 = 0.14 * sw + 0.08 * sw * sw;
    return (s1 + sw2 * s2 + sw3 * s3) / (1.0 + sw2);
}

// Phase lag, in cycles, of the engine's LR4 low-pass (two TPT Butterworth
// sections at `cutoff`, running at `sampleRate`) at `hz`. The TPT section is the
// bilinear transform of 1 / (s^2 + sqrt2 s + 1) with the cutoff pre-warped, so
// at hz its response is the analogue one at W = tan(pi hz / fs) / tan(pi fc / fs):
// each section lags atan2(sqrt2 W, 1 - W^2).
inline double lr4LowpassLagCycles(double hz, double cutoff, double sampleRate) noexcept HBA_NONBLOCKING {
    if (hz <= 0.0 || hz >= 0.499 * sampleRate)
        return 0.0;
    const double w = std::tan(hba::dsp::kPi * hz / sampleRate) / hba::dsp::SvfCoefs::prewarp(cutoff, sampleRate);
    const double section = std::atan2(1.0 / hba::dsp::kButterworthQ * w, 1.0 - w * w);
    return 2.0 * section / hba::dsp::kTwoPi;
}

// |H| of the engine's LR4 low-pass (two TPT Butterworth sections) at `hz`:
// 1 / (1 + W^4) with W the pre-warped frequency ratio. Zero at and above
// Nyquist, where the decimator has already removed the sub.
inline double lr4LowpassMagnitude(double hz, double cutoff, double sampleRate) noexcept HBA_NONBLOCKING {
    if (hz >= 0.499 * sampleRate)
        return 0.0;
    const double w =
        std::tan(hba::dsp::kPi * std::max(0.0, hz) / sampleRate) / hba::dsp::SvfCoefs::prewarp(cutoff, sampleRate);
    const double w2 = w * w;
    return 1.0 / (1.0 + w2 * w2);
}

// One harmonic of the sub as the output plays it: its level (the oscillator at unit amplitude, before Sub
// level) and its phase (radians) against n times the master's phase.
struct SubHarmonic {
    double level = 0.0, phase = 0.0;
};
inline SubHarmonic subHarmonicAtOutput(int n, double warmth, double fitDegrees, double f0, double splitHz,
                                       double sampleRate) noexcept {
    const SubWarmth a = subWarmthHarmonics(warmth);
    const bool warm = warmth > 1.0e-5;
    const double scale = warm ? 1.0 / (1.0 + a.second) : 1.0;
    const double amplitude = n == 1 ? scale : !warm ? 0.0 : n == 2 ? a.second * scale : n == 3 ? a.third * scale : 0.0;
    const double hz = static_cast<double>(n) * f0;
    // The oscillator runs ahead of the master by the low-pass's lag at f0 and by Fit; the low-pass then lags
    // harmonic n by its own lag at n f0.
    const double lead = lr4LowpassLagCycles(f0, splitHz, sampleRate) + fitDegrees / 360.0;
    const double phase =
        hba::dsp::kTwoPi * (static_cast<double>(n) * lead - lr4LowpassLagCycles(hz, splitHz, sampleRate));
    return {amplitude * lr4LowpassMagnitude(hz, splitHz, sampleRate), phase};
}

// The sub as the output plays it, at a master phase (in cycles): Warmth's harmonics through the low-pass,
// run ahead by Fit.
struct SubAtOutput {
    SubHarmonic harmonic[3];
    double at(double cycles) const noexcept {
        double y = 0.0;
        for (int n = 1; n <= 3; ++n) {
            const auto& h = harmonic[n - 1];
            y += h.level * std::sin(static_cast<double>(n) * hba::dsp::kTwoPi * cycles + h.phase);
        }
        return y;
    }
};
inline SubAtOutput subAtOutput(double warmth, double fitDegrees, double f0, double splitHz,
                               double sampleRate) noexcept {
    SubAtOutput s;
    for (int n = 1; n <= 3; ++n)
        s.harmonic[n - 1] = subHarmonicAtOutput(n, warmth, fitDegrees, f0, splitHz, sampleRate);
    return s;
}

} // namespace tf
