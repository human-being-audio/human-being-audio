// SPDX-License-Identifier: GPL-3.0-or-later
// The Granular engine's laws (hba/dsp/grain_engine.h), each one the engine calls: a grain's length and window for
// each Taper, how loud each tap is and how the taps sum, a grain's pan, and where a grain starts so that it lines up
// with the one already playing (Smooth).
#pragma once

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/sample_view.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace hba::dsp {

// The grain window choice, in the order of the Taper row (hba/core/sample_engine_params.h).
enum class GrainTaper : std::uint8_t { smooth, sharp, pluck, swell };

inline constexpr int kGrainTaperCount = 4;
inline constexpr double kGrainSizeMinMs = 2.0;
inline constexpr double kGrainSizeMaxMs = 250.0;
inline constexpr double kGrainDensityMin = 1.0;
inline constexpr double kGrainDensityMax = 10.0;
inline constexpr int kGrainMaxTaps = 8;
// How far behind the head the last of eight taps reads at Spacing 1, per tap: 0.25 s of file.
inline constexpr double kGrainTapSpanSeconds = 0.25;
// Each tap's level against the one before.
inline constexpr double kGrainTapDecay = 0.7;
// How far either side of where a grain would start Smooth 1 looks for a start that lines up, in file seconds: more
// than half the period of anything above 42 Hz.
inline constexpr double kGrainSearchSeconds = 0.012;
// How long a jump of the head crosses over, and how long the template that lines grains up is.
inline constexpr double kGrainCrossSeconds = kSampleCrossSeconds;
inline constexpr int kGrainTemplate = 64;
// The most of the file one grain reads, in seconds of it: Size 250 ms played eight times as fast. A grain is checked
// for the onset ahead of it over all it reads, so this bounds what one birth may have to scan.
inline constexpr double kGrainReachSeconds = 2.0;

// A grain's length in output samples at `rate`: Size, shortened where at `rho` file frames a sample it would read
// more than kGrainReachSeconds of a file at `fileRate`.
inline double grainLength(double sizeMs, double rate, double rho, double fileRate) noexcept HBA_NONBLOCKING {
    const double len = std::clamp(sizeMs, kGrainSizeMinMs, kGrainSizeMaxMs) * 1.0e-3 * rate;
    return rho > 0.0 ? std::min(len, std::max(1.0, kGrainReachSeconds * fileRate / rho)) : len;
}

// The four windows, tabulated once: Smooth a Hann window; Sharp flat with a tenth of the grain fading at each end;
// Pluck in over the first twentieth and out as a quarter cosine; Swell the reverse of Pluck. Each peaks at 1.
class GrainWindows {
  public:
    static constexpr int kPoints = 1024;

    // The window at phase x in [0, 1].
    double at(GrainTaper taper, double x) const noexcept HBA_NONBLOCKING {
        if (!(x > 0.0) || !(x < 1.0))
            return 0.0;
        const double p = x * kPoints;
        const auto i = static_cast<std::size_t>(p);
        const auto& t = table_[static_cast<std::size_t>(taper)];
        return static_cast<double>(t[i]) + (p - static_cast<double>(i)) * static_cast<double>(t[i + 1] - t[i]);
    }

    // Where the window first reaches 1.
    static constexpr double peak(GrainTaper taper) noexcept HBA_NONBLOCKING {
        return taper == GrainTaper::smooth  ? 0.5
               : taper == GrainTaper::sharp ? 0.1
               : taper == GrainTaper::pluck ? 0.05
                                            : 0.95;
    }

    // The window's exact value, what the table holds.
    static double exact(GrainTaper taper, double x) noexcept HBA_NONBLOCKING {
        constexpr double pi = 3.14159265358979323846;
        if (!(x > 0.0) || !(x < 1.0))
            return 0.0;
        const auto rise = [](double u) noexcept HBA_NONBLOCKING { return 0.5 - 0.5 * std::cos(pi * u); };
        switch (taper) {
        case GrainTaper::smooth:
            return rise(2.0 * x);
        case GrainTaper::sharp:
            return x < 0.1 ? rise(x / 0.1) : x > 0.9 ? rise((1.0 - x) / 0.1) : 1.0;
        case GrainTaper::pluck:
            return x < 0.05 ? rise(x / 0.05) : std::cos(0.5 * pi * (x - 0.05) / 0.95);
        case GrainTaper::swell:
            return x > 0.95 ? rise((1.0 - x) / 0.05) : std::cos(0.5 * pi * (0.95 - x) / 0.95);
        }
        return 0.0;
    }

    static const GrainWindows& shared() {
        static const GrainWindows windows = build();
        return windows;
    }

  private:
    static GrainWindows build() {
        GrainWindows w;
        for (int k = 0; k < kGrainTaperCount; ++k)
            for (int i = 0; i <= kPoints + 1; ++i)
                w.table_[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)] =
                    static_cast<float>(exact(static_cast<GrainTaper>(k), static_cast<double>(i) / kPoints));
        return w;
    }

    std::array<std::array<float, kPoints + 2>, kGrainTaperCount> table_{};
};

// Tap k's level (k = 0 is the head's own stream), before the taps are summed.
inline double grainTapGain(int k) noexcept HBA_NONBLOCKING { return std::pow(kGrainTapDecay, k); }

// How far behind the head tap k reads, in file frames.
inline double grainTapOffset(int k, double spacing, double fileRate) noexcept HBA_NONBLOCKING {
    return static_cast<double>(k) * std::clamp(spacing, 0.0, 1.0) * kGrainTapSpanSeconds * fileRate;
}

// What the summed taps are scaled by: between what keeps the level of taps that add as amplitudes (a steady tone the
// taps read in step) and of taps that add as powers (noise, or anything read far apart), so that adding taps moves
// the level by no more than half the difference either way (3.5 dB at eight taps).
inline double grainTapNormalisation(int taps) noexcept HBA_NONBLOCKING {
    double sum = 0.0, squares = 0.0;
    for (int k = 0; k < taps; ++k) {
        const double g = grainTapGain(k);
        sum += g;
        squares += g * g;
    }
    return 1.0 / std::sqrt(sum * std::sqrt(squares));
}

// What a stream's overlapping grains are divided by so that they sum to the level of their windows' sum, held at
// one: where they read in step (`coherence` 1, as lined-up grains do) their amplitudes add, so it is the windows'
// sum; where they do not (0, noise read at other places) their powers add, so it is the root of their squares' sum.
// Where the windows' sum is below one, a window alone keeps its shape and Density below two leaves its gaps.
inline double grainOverlapNormaliser(double sum, double squares, double coherence) noexcept HBA_NONBLOCKING {
    if (!(sum > 0.0))
        return 1.0;
    const double c = std::clamp(coherence, 0.0, 1.0);
    return std::sqrt(c * sum * sum + (1.0 - c) * squares) * std::max(1.0, sum) / sum;
}

// A grain's two sides' gains for a pan of `u` in [-1, 1] at Spread `spread`: equal power, unity at the centre.
struct GrainPan {
    double left = 1.0;
    double right = 1.0;
};

inline GrainPan grainPan(double spread, double u) noexcept HBA_NONBLOCKING {
    constexpr double quarter = 0.78539816339744830962;
    const double theta = quarter * (1.0 + std::clamp(spread, 0.0, 1.0) * std::clamp(u, -1.0, 1.0));
    return {std::sqrt(2.0) * std::cos(theta), std::sqrt(2.0) * std::sin(theta)};
}

// The two sides' sum at frame position p, read linearly; 0 outside [view.first, view.frames).
inline double grainProbe(const SampleView& view, double p) noexcept HBA_NONBLOCKING {
    const double f = std::floor(p);
    if (!(f >= static_cast<double>(view.first)) || !(f + 1.0 < static_cast<double>(view.frames)))
        return 0.0;
    const auto i = static_cast<std::size_t>(f);
    const double t = p - f;
    double y = 0.0;
    for (int c = 0; c < view.channels; ++c) {
        const float* x = view.channel[static_cast<std::size_t>(c)];
        y += static_cast<double>(x[i]) + t * static_cast<double>(x[i + 1] - x[i]);
    }
    return y;
}

// How alike two reads in direction `dir` at `rate` are over `count` samples from `offset`: their normalised
// correlation, 1 where either is silent.
inline double grainCorrelation(const SampleView& view, int dir, double a, double b, double rate, double offset,
                               int count) noexcept HBA_NONBLOCKING {
    const double stride = dir * std::max(rate, 0.25);
    double dot = 0.0, ea = 0.0, eb = 0.0;
    for (int k = 0; k < count; ++k) {
        const double x = grainProbe(view, a + stride * (offset + k));
        const double y = grainProbe(view, b + stride * (offset + k));
        dot += x * y;
        ea += x * x;
        eb += y * y;
    }
    return ea > 1.0e-12 && eb > 1.0e-12 ? dot / std::sqrt(ea * eb) : 1.0;
}

// How much a start's distance from the target counts against how well it lines up, at the search's edge: among
// starts that match alike the nearest wins, so the grains stay centred on the head however they are lined up.
inline constexpr double kGrainAlignPull = 0.25;

// Where a grain reading in direction `dir` at `rate` file frames a sample should start, within [lo, hi] and
// `radius` of `target`, so that its first `offset` + kGrainTemplate samples best match what a grain now at `ref`
// will read over the same samples (normalised correlation of the two sides' sum, less kGrainAlignPull for distance).
// The continuation itself (ref) is kept where it is within `keep` of the target, so a head moving at the read's own
// speed plays the file through unbroken; elsewhere starts within half a template of it are passed over, as matching
// itself would let the grains run ahead of the head. `score` is the chosen start's correlation (1 where the template
// is silent). Reads only [view.first, view.frames).
inline double grainAlignedStart(const SampleView& view, int dir, double ref, double target, double radius, double rate,
                                double lo, double hi, double offset, double keep,
                                double& score) noexcept HBA_NONBLOCKING {
    const auto at = [&view](double p) noexcept HBA_NONBLOCKING { return grainProbe(view, p); };
    const double stride = dir * std::max(rate, 0.25);
    std::array<double, kGrainTemplate> wave{};
    double energy = 0.0;
    for (int k = 0; k < kGrainTemplate; ++k) {
        const double y = at(ref + stride * (offset + k));
        wave[static_cast<std::size_t>(k)] = y;
        energy += y * y;
    }
    target = std::clamp(target, lo, hi);
    score = 1.0;
    if (energy < 1.0e-12)
        return target;
    const auto match = [&](double start) noexcept HBA_NONBLOCKING -> double {
        double dot = 0.0, e = 0.0;
        for (int k = 0; k < kGrainTemplate; ++k) {
            const double y = at(start + stride * (offset + k));
            dot += wave[static_cast<std::size_t>(k)] * y;
            e += y * y;
        }
        return e > 1.0e-12 ? dot / std::sqrt(energy * e) : 0.0;
    };
    if (ref >= lo && ref <= hi && std::abs(ref - target) <= keep) {
        if (const double m = match(ref); m > 0.999) {
            score = m;
            return ref;
        }
    }
    const double from = std::max(lo, target - radius);
    const double to = std::min(hi, target + radius);
    if (radius < 1.0 || !(to >= from)) {
        score = match(target);
        return target;
    }
    const double near = 0.5 * kGrainTemplate;
    const auto pulled = [&](double start, double m) noexcept HBA_NONBLOCKING {
        return m - kGrainAlignPull * std::abs(start - target) / radius;
    };
    // The coarse grid keeps its three best by the pulled score: a grid coarser than a tone's period can rank the
    // nearer peak lower until both are refined.
    constexpr int kCoarse = 24;
    constexpr int kKeep = 3;
    const double step = (to - from) / kCoarse;
    std::array<double, kKeep> peaks{}, peakValue{};
    for (int j = 0; j < kKeep; ++j)
        peakValue[static_cast<std::size_t>(j)] = -1.0e300;
    for (int i = 0; i <= kCoarse; ++i) {
        const double c = from + step * i;
        if (std::abs(c - ref) < near)
            continue;
        double value = pulled(c, match(c));
        double place = c;
        for (int j = 0; j < kKeep; ++j) {
            const auto slot = static_cast<std::size_t>(j);
            if (value > peakValue[slot]) {
                std::swap(value, peakValue[slot]);
                std::swap(place, peaks[slot]);
            }
        }
    }
    double best = target, bestValue = -1.0e300;
    score = 0.0;
    for (int j = 0; j < kKeep; ++j) {
        if (peakValue[static_cast<std::size_t>(j)] < -1.0e299)
            continue;
        // Each peak is found by correlation alone, as a pull would move it off the tone's phase toward the target
        // and, birth after birth, bend the pitch.
        double x = peaks[static_cast<std::size_t>(j)];
        double mx = match(x);
        double fine = step;
        for (int pass = 0; pass < 3; ++pass) {
            fine *= 0.25;
            const double centre = x;
            for (int i = -4; i <= 4; ++i) {
                const double c = std::clamp(centre + fine * i, from, to);
                if (i == 0 || std::abs(c - ref) < near)
                    continue;
                if (const double m = match(c); m > mx) {
                    x = c;
                    mx = m;
                }
            }
        }
        // The peak between the last lattice's points, from the parabola through them.
        const double below = std::clamp(x - fine, from, to), above = std::clamp(x + fine, from, to);
        const double mb = match(below), ma = match(above);
        const double curve = mb - 2.0 * mx + ma;
        if (curve < 0.0 && below < x && above > x) {
            const double c = std::clamp(x + 0.5 * fine * (mb - ma) / curve, below, above);
            if (const double m = match(c); m > mx && std::abs(c - ref) >= near) {
                x = c;
                mx = m;
            }
        }
        if (const double value = pulled(x, mx); value > bestValue) {
            bestValue = value;
            best = x;
            score = mx;
        }
    }
    if (bestValue < -1.0e299) {
        score = match(target);
        return target;
    }
    return best;
}

} // namespace hba::dsp
