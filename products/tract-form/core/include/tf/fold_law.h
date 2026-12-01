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

// One cycle of a unit sine at f0 through the fold as played, once its 10 Hz DC blocker has settled:
// `points` samples at phases i / points (i from 0). The shaper runs at the fold's own rate (at least 32768
// samples a cycle at the lowest notes) and the blocker, y[n] = x[n] - x[n-1] + r y[n-1], is run over that
// cycle from its steady state (the state a cycle leaves it in, solved in closed form), so the picture
// carries what the blocker does: it takes out the cycle's mean and tilts what follows each jump a little.
inline std::vector<double> foldOnSine(FoldType type, double gain, double offset, double warp, double f0,
                                      double foldRate, std::size_t points) {
    std::vector<double> out(points);
    if (points == 0 || !(f0 > 0.0) || !(foldRate > 0.0))
        return out;
    const double rate = std::min(foldRate, 32768.0 * f0);
    const auto period = std::max<std::size_t>(points, static_cast<std::size_t>(std::lround(rate / f0)));
    const double r = std::exp(-hba::dsp::kTwoPi * kFoldDcHz / rate);
    std::vector<double> wet(period);
    const double step = hba::dsp::kTwoPi / static_cast<double>(period);
    for (std::size_t n = 0; n < period; ++n)
        wet[n] = foldTransferAt(type, gain, offset, std::sin(step * static_cast<double>(n)));
    // From rest, one cycle leaves the blocker at z; in steady state it starts and ends each cycle at
    // s = z / (1 - r^period).
    double y = 0.0;
    for (std::size_t n = 0; n < period; ++n)
        y = wet[n] - wet[n == 0 ? period - 1 : n - 1] + r * y;
    y /= 1.0 - std::pow(r, static_cast<double>(period));
    std::vector<double> blocked(period);
    for (std::size_t n = 0; n < period; ++n)
        blocked[n] = y = wet[n] - wet[n == 0 ? period - 1 : n - 1] + r * y;
    // Each point at its own phase, between the two samples around it.
    for (std::size_t i = 0; i < points; ++i) {
        const double at = static_cast<double>(i) * static_cast<double>(period) / static_cast<double>(points);
        const auto n = static_cast<std::size_t>(at);
        const double frac = at - static_cast<double>(n);
        const double wetAt = blocked[n] + frac * (blocked[(n + 1) % period] - blocked[n]);
        out[i] = (1.0 - warp) * std::sin(step * at) + warp * wetAt;
    }
    return out;
}

} // namespace tf
