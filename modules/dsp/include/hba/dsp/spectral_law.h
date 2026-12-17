// SPDX-License-Identifier: GPL-3.0-or-later
// The Spectral engine's laws (hba/dsp/spectral_engine.h), each one the engine runs on every frame and the editor
// draws: a frame's length at a rate, the band Low and High leave, Comb's teeth and how far its level is made up,
// Sift's threshold under the loudest peak, how long Blur holds a bin and how far Fill throws a bin's phase.
//
// Frequencies are the output's: what is heard, whatever the file's rate and the pitch it is played at.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace hba::dsp {

// A frame lasts about this long at any rate: its length in samples is the power of two nearest, a hop a quarter of it.
inline constexpr double kSpectralFrameSeconds = 0.04;
inline constexpr int kSpectralMinFrame = 64;
inline constexpr int kSpectralMaxFrame = 2048;
inline constexpr int kSpectralOverlap = 4;
// Above this output rate the frames are made at a half, a quarter or an eighth of it and the result interpolated up:
// nothing over 20 kHz is kept, so a 192 kHz voice costs what a 48 kHz one does.
inline constexpr double kSpectralInnerRateLimit = 64000.0;

// Low and High's ends: at these the band is the whole spectrum.
inline constexpr double kSpectralLowestHz = 20.0;
inline constexpr double kSpectralHighestHz = 20000.0;
// Each edge of the band rises (or falls) over this much of an octave, inside the band.
inline constexpr double kSpectralEdgeOctaves = 1.0 / 6.0;

// Formant moves the spectrum's shape at most this far either way (the row every product offers).
inline constexpr double kSpectralFormantSemitones = 24.0;

// Comb's root where the file names no pitch: middle C.
inline constexpr double kSpectralCombRootHz = 261.6255653005986;

// Sift keeps the peaks within this of the loudest, from Sift's least to its most, over a knee this wide.
inline constexpr double kSpectralSiftLeastDb = -80.0;
inline constexpr double kSpectralSiftMostDb = -6.0;
inline constexpr double kSpectralSiftKneeDb = 6.0;

// How long Blur holds a bin's level (its fall to 1/e), from its least to its most.
inline constexpr double kSpectralBlurShortestSeconds = 0.02;
inline constexpr double kSpectralBlurLongestSeconds = 4.0;

namespace spectral_law_detail {

inline constexpr double kPi = 3.14159265358979323846;

inline double rise(double x) noexcept HBA_NONBLOCKING {
    return x <= 0.0 ? 0.0 : x >= 1.0 ? 1.0 : 0.5 - 0.5 * std::cos(kPi * x);
}

} // namespace spectral_law_detail

// The engine's own rate for an output `rate`: the rate itself up to kSpectralInnerRateLimit, else halved until under
// it.
inline int spectralDecimation(double rate) noexcept HBA_NONBLOCKING {
    int d = 1;
    while (std::isfinite(rate) && rate / d >= kSpectralInnerRateLimit && d < 8)
        d *= 2;
    return d;
}

// A frame's length in samples at the engine's own rate.
inline int spectralFrameSize(double innerRate) noexcept HBA_NONBLOCKING {
    const double want = (std::isfinite(innerRate) && innerRate > 0.0 ? innerRate : 48000.0) * kSpectralFrameSeconds;
    int n = kSpectralMinFrame;
    while (n < kSpectralMaxFrame && want > 1.5 * n)
        n *= 2;
    return n;
}

// What Low and High leave of `hz`: nothing at or below `low`, nothing at or above `high`, all of it a sixth of an
// octave inside both. At kSpectralLowestHz Low cuts nothing, DC included, and at kSpectralHighestHz High cuts nothing.
inline double spectralBandGain(double hz, double low, double high) noexcept HBA_NONBLOCKING {
    using spectral_law_detail::rise;
    double g = 1.0;
    if (low > kSpectralLowestHz)
        g *= hz <= low ? 0.0 : rise(std::log2(hz / low) / kSpectralEdgeOctaves);
    if (high < kSpectralHighestHz)
        g *= hz >= high ? 0.0 : rise(std::log2(high / hz) / kSpectralEdgeOctaves);
    return g;
}

// How deep Comb's notches go (0 none, 1 to nothing) and how narrow its teeth are (a power of a raised cosine): the
// first half of Comb's travel deepens the notches, the second sharpens the teeth up to a sixteenth power.
inline double spectralCombDepth(double comb) noexcept HBA_NONBLOCKING { return std::clamp(2.0 * comb, 0.0, 1.0); }
inline double spectralCombSharpness(double comb) noexcept HBA_NONBLOCKING {
    return std::exp2(4.0 * std::clamp(2.0 * comb - 1.0, 0.0, 1.0));
}

// Comb's gain at `hz`: a tooth at every whole multiple of `rootHz` (the played pitch), a notch halfway between.
inline double spectralCombGain(double hz, double rootHz, double comb) noexcept HBA_NONBLOCKING {
    const double d = spectralCombDepth(comb);
    if (!(d > 0.0) || !(rootHz > 0.0))
        return 1.0;
    const double tooth = 0.5 + 0.5 * std::cos(2.0 * spectral_law_detail::kPi * hz / rootHz);
    return 1.0 - d + d * std::pow(tooth, spectralCombSharpness(comb));
}

// The most Comb's level is made up by: what keeps the power of a spectrum spread evenly over its teeth and notches
// (noise), one over the root of its gain's mean square across a tooth. A frame is made up by what it lost, up to this,
// so noise keeps its level and a tone on the teeth is not raised.
inline double spectralCombLevel(double comb) noexcept HBA_NONBLOCKING {
    constexpr int kPoints = 64;
    double sum = 0.0;
    for (int i = 0; i < kPoints; ++i) {
        const double g = spectralCombGain((i + 0.5) / kPoints, 1.0, comb);
        sum += g * g;
    }
    return sum > 0.0 ? std::sqrt(kPoints / sum) : 1.0;
}

// Sift's threshold under the frame's loudest peak, in dB (minus infinity at 0: everything is kept).
inline double spectralSiftThresholdDb(double sift) noexcept HBA_NONBLOCKING {
    if (!(sift > 0.0))
        return -HUGE_VAL;
    const double s = std::min(sift, 1.0);
    return kSpectralSiftLeastDb + (kSpectralSiftMostDb - kSpectralSiftLeastDb) * s;
}

// What Sift leaves of a peak `dbUnderLoudest` under the frame's loudest (0 for the loudest itself): all of it at or
// over the threshold, none of it a knee under, a raised cosine between.
inline double spectralSiftGain(double dbUnderLoudest, double sift) noexcept HBA_NONBLOCKING {
    const double t = spectralSiftThresholdDb(sift);
    if (!std::isfinite(t))
        return 1.0;
    return spectral_law_detail::rise((dbUnderLoudest - (t - kSpectralSiftKneeDb)) / kSpectralSiftKneeDb);
}

// How long Blur holds a bin's level after it falls: 0 at Blur 0, else from kSpectralBlurShortestSeconds to
// kSpectralBlurLongestSeconds, evenly in log time.
inline double spectralBlurSeconds(double blur) noexcept HBA_NONBLOCKING {
    if (!(blur > 0.0))
        return 0.0;
    const double b = std::min(blur, 1.0);
    return kSpectralBlurShortestSeconds * std::pow(kSpectralBlurLongestSeconds / kSpectralBlurShortestSeconds, b);
}

// What of a held level is left a hop of `hopSeconds` later.
inline double spectralBlurRetain(double blur, double hopSeconds) noexcept HBA_NONBLOCKING {
    const double s = spectralBlurSeconds(blur);
    return s > 0.0 ? std::exp(-hopSeconds / s) : 0.0;
}

// How far Fill turns each bin's phase on each frame, at most, either way: half a turn at Fill 1, which is noise.
inline double spectralFillSpread(double fill) noexcept HBA_NONBLOCKING {
    return spectral_law_detail::kPi * std::clamp(std::isfinite(fill) ? fill : 0.0, 0.0, 1.0);
}

// The share of a bin's power that keeps its phase when Fill turns it by a random angle within the spread: the square
// of the turn's mean, sin(spread) / spread. The rest is noise spread evenly over the frame.
inline double spectralFillKept(double fill) noexcept HBA_NONBLOCKING {
    const double s = spectralFillSpread(fill);
    return s > 1.0e-9 ? std::pow(std::sin(s) / s, 2.0) : 1.0;
}

} // namespace hba::dsp
