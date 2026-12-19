// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sn/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace sn {

inline constexpr int kHarmonics = 128;

constexpr int harmonicBand(int harmonic) noexcept {
    return harmonic < 3 ? -1 : harmonic < 8 ? 0 : harmonic < 21 ? 1 : 2;
}

// Sine, saw, hollow reed and a struck glass spectrum. All partials start in phase.
constexpr double partialGain(double shape, int harmonic) noexcept HBA_NONBLOCKING {
    if (harmonic < 1 || harmonic > kHarmonics)
        return 0;
    const double sine = harmonic == 1 ? 1.0 : 0.0;
    const double saw = 0.78 / harmonic;
    const double hollow = harmonic % 2 == 1 ? 0.9 / harmonic : 0.0;
    const double bell = harmonic == 1    ? 0.66
                        : harmonic == 2  ? 0.34
                        : harmonic == 5  ? 0.38
                        : harmonic == 9  ? 0.28
                        : harmonic == 14 ? 0.19
                        : harmonic == 23 ? 0.15
                        : harmonic == 37 ? 0.08
                        : harmonic == 59 ? 0.04
                                         : 0.0;
    const double x = std::clamp(shape, 0., 1.) * 3;
    if (x < 1)
        return sine + x * (saw - sine);
    if (x < 2)
        return saw + (x - 1) * (hollow - saw);
    return hollow + (x - 2) * (bell - hollow);
}

inline double bandGain(double db, double focus, int band) noexcept HBA_NONBLOCKING {
    if (band < 0 || band >= 3)
        return 1.0;
    const double tilt = (2 * focus - 1) * (3 + 6 * band);
    return hba::dsp::dbToGain(db + tilt);
}

// Shear changes the speed inside a bar, with derivative 1 + 0.95 * shear * cos(2πt).
// Time always runs forward and every integer rate still returns to zero on a downbeat.
inline double beatPhase(double barPhase, double rate, double shear) noexcept HBA_NONBLOCKING {
    const double bar = hba::dsp::frac(barPhase);
    const double warped =
        bar + (0.95 / hba::dsp::kTwoPi) * std::clamp(shear, -1., 1.) * std::sin(hba::dsp::kTwoPi * bar);
    return hba::dsp::frac(std::round(std::clamp(rate, 0., 16.)) * warped);
}

inline constexpr std::array<ParamId, 3> kRateIds{ParamId::lowRate, ParamId::midRate, ParamId::highRate};
inline constexpr std::array<ParamId, 3> kGainIds{ParamId::lowGain, ParamId::midGain, ParamId::highGain};

// The same reference as the stopped spectrum. The free partner is in phase at
// the start of a note. During playback the partial meter uses its actual drift.
struct ClockPair {
    double real, imag;
    double magnitude() const noexcept { return std::sqrt(real * real + imag * imag); }
};

inline ClockPair clockPair(double phase, double split) noexcept {
    const double angle = phase * hba::dsp::kTwoPi;
    return {1. + .5 * split * (std::cos(angle) - 1.), .5 * split * std::sin(angle)};
}

// Pair power = 1 - split * (2 - split) * sin²(π phase). If the pair never
// reaches half power, the shaded region has no height.
inline double halfPowerSplit(double phase) noexcept {
    const double s = std::sin(hba::dsp::kPi * phase);
    return s * s <= .5 ? 1. : 1. - std::sqrt(1. - .5 / (s * s));
}

struct PartialFrame {
    double shapeA = 0;
    double shapeB = 0;
    double levelA = 0;
    double levelB = 0;
    double split = 1;
    std::array<double, 3> gains{};
};

// Sum the pre-filter mono magnitudes of the two oscillators by harmonic number.
// The free partner advances h times as fast as its fundamental. The locked partner
// advances at one rate across the band. Vector addition includes their cancellation.
template <class Weight>
inline std::array<float, kHarmonics> partialMagnitudes(const PartialFrame& tone, const std::array<double, 3>& phases,
                                                       double offsetA, double offsetB,
                                                       Weight weight) noexcept HBA_NONBLOCKING {
    std::array<float, kHarmonics> result{};
    std::array<double, 3> real{}, imag{};
    for (std::size_t b = 0; b < 3; ++b) {
        const double twist = hba::dsp::kTwoPi * phases[b];
        real[b] = 1 + tone.split * std::cos(twist);
        imag[b] = tone.split * std::sin(twist);
    }
    for (int h = 1; h <= kHarmonics; ++h) {
        const double a = tone.levelA * partialGain(tone.shapeA, h) * weight(h, false);
        const double b = tone.levelB * partialGain(tone.shapeB, h) * weight(h, true);
        double value = a + b;
        if (h > 2 && value > 0) {
            const auto band = static_cast<std::size_t>(harmonicBand(h));
            auto depth = [&](double offset) noexcept HBA_NONBLOCKING {
                const auto angle = hba::dsp::kTwoPi * h * offset;
                const double x = real[band] + (1 - tone.split) * std::cos(angle);
                const double y = imag[band] + (1 - tone.split) * std::sin(angle);
                return std::sqrt(x * x + y * y);
            };
            value = 0.5 * tone.gains[band] * (a * depth(offsetA) + b * depth(offsetB));
        }
        result[static_cast<std::size_t>(h - 1)] = static_cast<float>(value);
    }
    return result;
}

// At rest there is no played pitch to impose a Nyquist limit.
inline std::array<float, kHarmonics> previewHarmonics(const Params& p, double barPhase, double detunePhase = 0.0,
                                                      double detunePhaseB = 0.0) noexcept HBA_NONBLOCKING {
    PartialFrame frame{p[ParamId::oscAShape], p[ParamId::oscBShape], p[ParamId::oscALevel], p[ParamId::oscBLevel],
                       p[ParamId::split]};
    std::array<double, 3> phases{};
    for (std::size_t b = 0; b < 3; ++b) {
        phases[b] = beatPhase(barPhase, p[kRateIds[b]], p[ParamId::shear]);
        frame.gains[b] = bandGain(p[kGainIds[b]], p[ParamId::focus], static_cast<int>(b));
    }
    return partialMagnitudes(frame, phases, detunePhase, detunePhaseB, [](int, bool) noexcept { return 1.; });
}

} // namespace sn
