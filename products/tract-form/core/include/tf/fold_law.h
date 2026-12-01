// SPDX-License-Identifier: AGPL-3.0-or-later
// The fold as one law with two readers: the engine runs it (engine/src/fold.h) and the Fold page draws it
// (ui/src/graph_curves.cpp); tests/engine/PictureTruthTests.cpp holds the two together.
//
// Per sample, at the fold's own rate (the oversampled rate, raised to about 768 kHz around the fold):
//   wet = shape(g x + 0.5 asym) - shape(0.5 asym),  g = feel::driveGain(Drive)
// through hba::dsp's ADAA2 shaper for the type, then a 10 Hz DC blocker; Warp mixes it with the dry input:
//   out = (1 - warp) x + warp dcBlock(wet).
// A static picture draws `shape` itself; ADAA2's smoothing (a fraction of a sample at the fold's rate) and
// the one sample by which dry and wet both trail the input are left out.
#pragma once

#include "tf/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oversampling.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace tf {

// The DC blocker after the fold.
inline constexpr double kFoldDcHz = 10.0;

inline hba::dsp::ShaperModel toShaperModel(FoldType type) noexcept HBA_NONBLOCKING {
    switch (type) {
    case FoldType::fold:
        return hba::dsp::ShaperModel::fold;
    case FoldType::sine:
        return hba::dsp::ShaperModel::sine;
    case FoldType::tube:
        return hba::dsp::ShaperModel::tube;
    case FoldType::buchla:
        return hba::dsp::ShaperModel::buchla;
    case FoldType::clip:
        return hba::dsp::ShaperModel::clip;
    case FoldType::parabolic:
        return hba::dsp::ShaperModel::parabolic;
    case FoldType::asymSoft:
        return hba::dsp::ShaperModel::asymSoft;
    case FoldType::asymTube:
        return hba::dsp::ShaperModel::asymTube;
    case FoldType::wrap:
        return hba::dsp::ShaperModel::wrap;
    case FoldType::rectifier:
        return hba::dsp::ShaperModel::rectifier;
    case FoldType::bounce:
        return hba::dsp::ShaperModel::bounce;
    }
    return hba::dsp::ShaperModel::fold;
}

// The fold's own rate, as a factor of the host rate: 16x at 44.1/48 kHz, 8x at 88.2/96 kHz and 4x
// above (about 768 kHz at every host rate). Where Quality already runs at or above it, the fold runs at
// Quality's rate.
inline int foldTargetFactor(double sampleRate) {
    const int divisor = sampleRate >= 176400.0 ? 4 : sampleRate >= 88200.0 ? 2 : 1;
    return hba::dsp::kMaxOversampling / divisor;
}
// The rate the fold runs at in Hz, for the host's rate and Quality's factor.
inline double foldRateHz(double sampleRate, int factor) {
    return sampleRate * static_cast<double>(factor) *
           static_cast<double>(hba::dsp::LocalOversampler::localFactor(factor, foldTargetFactor(sampleRate)));
}

// The static transfer: what the shaper makes of an input x at drive gain `gain` and offset `offset`
// (0.5 Asym), less what it makes of the offset alone.
inline double foldTransferAt(FoldType type, double gain, double offset, double x) noexcept {
    const auto model = toShaperModel(type);
    return hba::dsp::evalShaper(model, gain * x + offset) - hba::dsp::evalShaper(model, offset);
}

// The 10 Hz DC blocker's response at `hz` for the fold's rate: (1 - z^-1) / (1 - r z^-1).
inline std::complex<double> foldDcResponse(double hz, double foldRate) noexcept {
    const double r = std::exp(-hba::dsp::kTwoPi * kFoldDcHz / foldRate);
    const std::complex<double> z1 = std::polar(1.0, -hba::dsp::kTwoPi * hz / foldRate);
    return (1.0 - z1) / (1.0 - r * z1);
}

// One cycle of a unit sine at f0 through the fold as played, once its DC blocker has settled: `points`
// samples at phases i / points (i from 0). The blocker is applied to each harmonic of the shaped cycle (a
// direct DFT of the samples), so it takes out the cycle's mean and shifts the lowest harmonics a little.
inline std::vector<double> foldOnSine(FoldType type, double gain, double offset, double warp, double f0,
                                      double foldRate, std::size_t points) {
    std::vector<double> wet(points), out(points);
    std::vector<std::complex<double>> twiddle(points), harmonic(points);
    const double step = hba::dsp::kTwoPi / static_cast<double>(points);
    for (std::size_t i = 0; i < points; ++i) {
        twiddle[i] = std::polar(1.0, step * static_cast<double>(i));
        wet[i] = foldTransferAt(type, gain, offset, twiddle[i].imag());
    }
    for (std::size_t m = 0; m < points; ++m) {
        std::complex<double> c{};
        for (std::size_t i = 0; i < points; ++i)
            c += wet[i] * std::conj(twiddle[(m * i) % points]);
        // Harmonic m, or (points - m) below zero.
        const double n =
            m <= points / 2 ? static_cast<double>(m) : static_cast<double>(m) - static_cast<double>(points);
        const std::complex<double> h = m == 0 ? std::complex<double>{} : foldDcResponse(n * f0, foldRate);
        harmonic[m] = c * h / static_cast<double>(points);
    }
    for (std::size_t i = 0; i < points; ++i) {
        std::complex<double> y{};
        for (std::size_t m = 0; m < points; ++m)
            y += harmonic[m] * twiddle[(m * i) % points];
        out[i] = (1.0 - warp) * twiddle[i].imag() + warp * y.real();
    }
    return out;
}

} // namespace tf
