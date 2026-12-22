// SPDX-License-Identifier: GPL-3.0-or-later
// The Granular engine's laws (hba/dsp/grain_engine.h), each one the engine calls: a grain's length and window for
// each Taper, how loud each tap is and how the taps sum, a grain's pan, where a grain starts so that it lines up with
// the one already playing (Smooth), and how far the grains thin where Density and Taps would cost a voice more than
// its budget.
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
// than half the period of anything above 36 Hz.
inline constexpr double kGrainSearchSeconds = 0.014;
// The span the template is spread over, about half a cycle there: 64 frames side by side at 48 kHz are a fourteenth of
// a cycle at 55 Hz and match almost anywhere.
inline constexpr double kGrainMatchSeconds = 0.012;
// How long a jump of the head crosses over, and how long the template that lines grains up is.
inline constexpr double kGrainCrossSeconds = kSampleCrossSeconds;
inline constexpr int kGrainTemplate = 64;
// Where in its gap each of a spread template's samples lies, 0..1: evenly spaced, every tone at a multiple of half
// their rate would match at any start. The golden ratio's multiples alone repeat nearly enough to leave such tones;
// those of the squares do not.
inline constexpr std::array<double, kGrainTemplate> kGrainScatter = [] {
    std::array<double, kGrainTemplate> at{};
    for (int k = 0; k < kGrainTemplate; ++k) {
        const double turns = 0.61803398874989484820 * k * k;
        at[static_cast<std::size_t>(k)] = turns - static_cast<int>(turns);
    }
    return at;
}();
// The most of the file one grain reads, in seconds of it: Size 250 ms played eight times as fast. A grain is checked
// for the onset ahead of it over all it reads, so this bounds what one birth may have to scan.
inline constexpr double kGrainReachSeconds = 2.0;

// A grain's length in output samples at `rate`: Size, shortened where at `rho` file frames a sample it would read
// more than kGrainReachSeconds of a file at `fileRate`.
inline double grainLength(double sizeMs, double rate, double rho, double fileRate) noexcept HBA_NONBLOCKING {
    const double len = std::clamp(sizeMs, kGrainSizeMinMs, kGrainSizeMaxMs) * 1.0e-3 * rate;
    return rho > 0.0 ? std::min(len, std::max(1.0, kGrainReachSeconds * fileRate / rho)) : len;
}

// A voice's budget, in frames weighed an output sample: every frame a grain's read weighs (SampleReader::read's count,
// a stereo file's frames kGrainStereoWork each), kGrainWork more for each grain sounding, and kGrainCompareWork for
// each frame Smooth compares to start one (grainAlignedStart's count). Fitted to a voice's time over 160 settings on
// an Apple M4 (within 7% at the median, 17% at the 90th percentile): 0.68 ns a frame weighed, 0.51 ns more a stereo
// frame, 19.6 ns a grain sounding and 1.26 ns a frame compared, besides 8.3 ns and 8.9 ns a tap that no thinning
// saves. The allowance is the same time a second at every rate: nine voices at the costliest settings Granular
// reaches take under half a core at 48 kHz at the 99th percentile of 512-sample blocks, and under one at 192 kHz.
// So a voice at 192 kHz lays about a quarter of the grains it lays at 48 kHz where the budget binds: a render with no
// deadline lifts it (GrainEngine::Params::budget) and plays at every rate what an unbudgeted voice plays.
inline constexpr double kGrainWorkAt48k = 1200.0;
inline constexpr double kGrainWork = 29.0;
inline constexpr double kGrainCompareWork = 1.87;
inline constexpr double kGrainStereoWork = 1.75;
// What a voice measures a read's cost over, and what Smooth's search is taken to cost before one has run: about what
// it costs (grainAlignedStart, and grainCorrelation's two reads of four templates).
inline constexpr double kGrainWorkSeconds = 0.005;
inline constexpr double kGrainSearchWork = 12000.0;
// How far past the budget a voice's grains may cost, over kGrainShedSeconds, before those sounding are shed rather than
// only the births thinned, and how often (in samples) that is checked.
inline constexpr double kGrainShedOver = 1.25;
inline constexpr double kGrainShedSeconds = 0.001;
inline constexpr int kGrainShedEvery = 32;

// What the reads only the taps' starts make may weigh past tap 0's, of a voice's allowance (GrainEngine): copies of a
// hit or of the start that read the same frames share their reads, and starts Spacing apart round a loop, which read
// frames no other copy reads, play as far as this fits, the quietest giving way. Measured at Taps 8 and the most
// Density from a loop's start, Spacing 0.0005 to 0.2, up to 19 semitones up: no 512-sample block weighs more than 1.3
// times the allowance at 44.1 to 192 kHz.
inline constexpr double kGrainAttackShare = 0.2;

inline double grainWorkAllowance(double rate) noexcept HBA_NONBLOCKING {
    return kGrainWorkAt48k * 48000.0 / std::max(rate, 1.0);
}

// The Density tap k (0 the first and loudest) plays at, of `taps` taps at `density` whose grains each cost `perGrain`
// frames weighed a sample: `density` while every tap's grains fit `allowance`; past it the quietest taps thin first,
// each down to none before the next thins, so what is lost is what is heard least. A tap thinned keeps its grains'
// times and lays fewer of them, and the overlap normaliser (grainOverlapNormaliser) keeps its level: its grains
// overlap less, down to gaps below a Density of two.
inline double grainTapDensity(int k, int taps, double density, double perGrain,
                              double allowance) noexcept HBA_NONBLOCKING {
    if (!(perGrain > 0.0) || !(allowance >= 0.0) || std::max(taps, 1) * density * perGrain <= allowance)
        return density;
    return std::clamp(allowance / perGrain - std::max(k, 0) * density, 0.0, density);
}

// What a picture shows of a tap's thinning: the Density its grains start at (GrainEngine::Report::density[k]) over the
// Density asked, 1 where it lays every grain, less as the budget thins it, 0 where only its attacks sound and past
// Taps. A tap that has not started yet (Report::waiting[k]: its head has not reached where the voice started) is not
// thinned and reads 1, though it lays nothing yet. Grains shed fade over a crossing, so their marks fall under their
// windows (GrainEngine::Mark::level). With the budget lifted every tap reads 1.
inline double grainTapShare(double played, double asked, bool waiting = false) noexcept HBA_NONBLOCKING {
    if (waiting)
        return 1.0;
    return asked > 0.0 && played > 0.0 ? std::min(played / asked, 1.0) : 0.0;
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

// One tap's copy of a hit's attack: which tap, the sample it starts sounding at, and how many samples its read is
// behind tap 0's (a tap that crosses the hit later reads it that much later; taps that start together at different
// places read behind by how far apart they are).
struct GrainTapCopy {
    int tap = 0;
    int start = 0;
    int behind = 0;
};

// The copies starting before `t` summed there, tap k grainTapGain(k) as loud: the larger side's magnitude.
inline double grainTapCopiesAt(int t, const float* envelope, const float* left, const float* right, int before,
                               int span, const GrainTapCopy* copies, const double* gains,
                               int count) noexcept HBA_NONBLOCKING {
    double l = 0.0, r = 0.0;
    for (int i = 0; i < count; ++i) {
        const int phase = t - copies[i].start;
        const int read = t - copies[i].behind + before;
        if (phase < 0 || phase >= span || read < 0 || read >= before + span)
            continue;
        const double g = gains[i] * envelope[phase];
        l += g * left[read];
        r += g * right[read];
    }
    return std::max(std::abs(l), std::abs(r));
}

// How much louder a hit's attack sounds through the taps than copies[0] (tap 0's, starting at 0 and behind by 0)
// alone: `envelope` holds the attack's gain over its `span` samples, `left` and `right` its read from `before` samples
// before copies[0] starts (a copy reading further behind than that reads nothing). Taps in step make it their gains'
// sum, taps further apart than an attack lasts make it one, and copies that overlap out of phase can make it less.
// GrainEngine measures every rate / 48 kHz output samples and plays each copy where it measured it, so over snares and
// hats at Taps 2 to 8, Spacing 0.0002 to 0.1, speed -1 to 1 and pitch 0.7 to 1.5 the taps' attack peaks within 1.6 dB
// of Taps 1's at 44.1 and 48 kHz and within 2.6 dB at 192 kHz, where a pitched-up broadband hit peaks between the
// samples measured. At 88.2, 96 and 176.4 kHz, a fraction of a unit apart or peaking between, within -3.8 to +3.2 dB.
inline double grainTapAttackPeak(const float* envelope, const float* left, const float* right, int before, int span,
                                 const GrainTapCopy* copies, int count) noexcept HBA_NONBLOCKING {
    count = std::clamp(count, 0, kGrainMaxTaps);
    if (count < 2 || span <= 0 || before < 0)
        return 1.0;
    std::array<double, kGrainMaxTaps> gains{};
    for (int i = 0; i < count; ++i)
        gains[static_cast<std::size_t>(i)] = grainTapGain(copies[i].tap);
    double alone = 0.0;
    for (int t = copies[0].start; t < copies[0].start + span; ++t)
        alone = std::max(alone, grainTapCopiesAt(t, envelope, left, right, before, span, copies, gains.data(), 1));
    // Every sample any copy sounds at, by when the copies start.
    std::array<int, kGrainMaxTaps> order{};
    for (int i = 0; i < count; ++i) {
        int at = i;
        while (at > 0 && copies[order[static_cast<std::size_t>(at - 1)]].start > copies[i].start) {
            order[static_cast<std::size_t>(at)] = order[static_cast<std::size_t>(at - 1)];
            --at;
        }
        order[static_cast<std::size_t>(at)] = i;
    }
    double sum = 0.0;
    int from = copies[order[0]].start;
    int to = from + span;
    for (std::size_t i = 1; i <= static_cast<std::size_t>(count); ++i) {
        const bool last = i == static_cast<std::size_t>(count);
        if (!last && copies[order[i]].start < to) {
            to = std::max(to, copies[order[i]].start + span);
            continue;
        }
        for (int t = from; t < to; ++t)
            sum = std::max(sum, grainTapCopiesAt(t, envelope, left, right, before, span, copies, gains.data(), count));
        if (!last) {
            from = copies[order[i]].start;
            to = from + span;
        }
    }
    return alone > 0.0 ? sum / alone : 1.0;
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

// How much a start's distance from the target counts against how well it lines up, at the search's edge, in radians of
// the phase its correlation implies: among starts that match alike the nearest wins, so the grains stay centred on the
// head however they are lined up. Against the correlation itself a low tone's nearer start would win out of phase, as
// one 20 degrees out still correlates at 0.94.
inline constexpr double kGrainAlignPull = 0.3;
// The correlation from which a peak inside the search is taken for a whole cycle, one that noise alone keeps from 1:
// the starts are judged against the best such peak. Against 1 the continuation, which matches itself exactly, would
// win over every other start in noise and run the grains ahead of the head; much lower, a sawtooth's harmonics pass
// for its cycle.
inline constexpr double kGrainAlignWhole = 0.85;

// Where a grain reading in direction `dir` at `rate` file frames a sample should start, within [lo, hi] and
// `radius` of `target`, so that its first `offset` + kGrainTemplate samples best match what a grain now at `ref`
// will read over the same samples (the phase between the two sides' sums, and kGrainAlignPull for distance).
// The continuation itself (ref) is kept where it is within `keep` of the target, so a head moving at the read's own
// speed plays the file through unbroken; elsewhere starts within half a template of it are passed over, as matching
// itself would let the grains run ahead of the head. `score` is the chosen start's correlation (1 where the template
// is silent). Reads only [view.first, view.frames). Adds to `compared`, where given, how many samples it compared: what
// it cost. The template's samples lie `spacing` output samples apart, scattered by kGrainScatter. Within `onward` of
// the target the continuation is a start like any other, pulled as they are: a tone longer than the search plays on
// until a cycle fits. Where Jitter widens `radius`, `onward` stays the search's own, as what plays on always lines up
// and would undo the jitter.
inline double grainAlignedStart(const SampleView& view, int dir, double ref, double target, double radius, double rate,
                                double lo, double hi, double offset, double keep, double& score,
                                int* compared = nullptr, double spacing = 1.0,
                                double onward = 0.0) noexcept HBA_NONBLOCKING {
    const auto at = [&view](double p) noexcept HBA_NONBLOCKING { return grainProbe(view, p); };
    const double stride = dir * std::max(rate, 0.25);
    std::array<double, kGrainTemplate> wave{}, reach{};
    double energy = 0.0;
    for (int k = 0; k < kGrainTemplate; ++k) {
        const double scatter = (spacing - 1.0) * kGrainScatter[static_cast<std::size_t>(k)];
        reach[static_cast<std::size_t>(k)] = stride * (offset + spacing * k + scatter);
        const double y = at(ref + reach[static_cast<std::size_t>(k)]);
        wave[static_cast<std::size_t>(k)] = y;
        energy += y * y;
    }
    if (compared != nullptr)
        *compared += kGrainTemplate;
    target = std::clamp(target, lo, hi);
    score = 1.0;
    if (energy < 1.0e-12)
        return target;
    // Each of `n` starts' correlation with the template, the same sums in the same order as one start at a time, with
    // up to eight in flight: one start's sums wait on each step before, several do not wait on one another. Where
    // every read of every start is inside the view, the reads skip grainProbe's bounds and find the channels once.
    constexpr int kBatch = 8;
    const double first = static_cast<double>(view.first), frames = static_cast<double>(view.frames);
    const auto inside = [&](double p) noexcept HBA_NONBLOCKING {
        const double f = std::floor(p);
        return f >= first && f + 1.0 < frames;
    };
    const auto matchAll = [&](const double* starts, int n, double* out) noexcept HBA_NONBLOCKING {
        std::array<double, kBatch> dot{}, e{};
        bool clear = view.channels >= 1 && view.channels <= 2;
        for (int j = 0; j < n && clear; ++j)
            clear = inside(starts[j] + reach.front()) && inside(starts[j] + reach.back());
        if (compared != nullptr)
            *compared += n * kGrainTemplate;
        const float* x0 = view.channel[0];
        const float* x1 = view.channels > 1 ? view.channel[1] : nullptr;
        if (clear && x1 == nullptr) {
            for (int k = 0; k < kGrainTemplate; ++k) {
                const double w = wave[static_cast<std::size_t>(k)], away = reach[static_cast<std::size_t>(k)];
                for (int j = 0; j < n; ++j) {
                    const double p = starts[j] + away;
                    const double f = std::floor(p);
                    const auto i = static_cast<std::size_t>(f);
                    const double t = p - f;
                    double y = 0.0;
                    y += static_cast<double>(x0[i]) + t * static_cast<double>(x0[i + 1] - x0[i]);
                    dot[static_cast<std::size_t>(j)] += w * y;
                    e[static_cast<std::size_t>(j)] += y * y;
                }
            }
        } else if (clear) {
            for (int k = 0; k < kGrainTemplate; ++k) {
                const double w = wave[static_cast<std::size_t>(k)], away = reach[static_cast<std::size_t>(k)];
                for (int j = 0; j < n; ++j) {
                    const double p = starts[j] + away;
                    const double f = std::floor(p);
                    const auto i = static_cast<std::size_t>(f);
                    const double t = p - f;
                    double y = 0.0;
                    y += static_cast<double>(x0[i]) + t * static_cast<double>(x0[i + 1] - x0[i]);
                    y += static_cast<double>(x1[i]) + t * static_cast<double>(x1[i + 1] - x1[i]);
                    dot[static_cast<std::size_t>(j)] += w * y;
                    e[static_cast<std::size_t>(j)] += y * y;
                }
            }
        } else {
            for (int k = 0; k < kGrainTemplate; ++k) {
                const double w = wave[static_cast<std::size_t>(k)], away = reach[static_cast<std::size_t>(k)];
                for (int j = 0; j < n; ++j) {
                    const double y = at(starts[j] + away);
                    dot[static_cast<std::size_t>(j)] += w * y;
                    e[static_cast<std::size_t>(j)] += y * y;
                }
            }
        }
        for (int j = 0; j < n; ++j) {
            const auto i = static_cast<std::size_t>(j);
            out[j] = e[i] > 1.0e-12 ? dot[i] / std::sqrt(energy * e[i]) : 0.0;
        }
    };
    const auto match = [&](double start) noexcept HBA_NONBLOCKING -> double {
        double m = 0.0;
        matchAll(&start, 1, &m);
        return m;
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
        return -std::acos(std::clamp(m, -1.0, 1.0)) - kGrainAlignPull * std::abs(start - target) / radius;
    };
    // The coarse grid keeps its three best peaks by the pulled score, each peak's height taken from the parabola
    // through its neighbours: a grid nearly as coarse as a tone's period lands anywhere on its peaks, and would rank by
    // that.
    constexpr int kCoarse = 24;
    constexpr int kKeep = 3;
    const double step = (to - from) / kCoarse;
    std::array<double, kCoarse + 1> grid{}, gridMatch{};
    int count = 0;
    for (int i = 0; i <= kCoarse; ++i) {
        const double c = from + step * i;
        if (std::abs(c - ref) >= near)
            grid[static_cast<std::size_t>(count++)] = c;
    }
    for (int i = 0; i < count; i += kBatch)
        matchAll(grid.data() + i, std::min(kBatch, count - i), gridMatch.data() + i);
    // A peak is uncut where the grid has both its neighbours: neither the search's edge nor the continuation cuts it.
    std::array<double, kKeep> peaks{}, peakValue{}, peakMatch{};
    std::array<bool, kKeep> peakUncut{};
    for (int j = 0; j < kKeep; ++j)
        peakValue[static_cast<std::size_t>(j)] = -1.0e300;
    for (int i = 0; i < count; ++i) {
        double place = grid[static_cast<std::size_t>(i)];
        double raw = gridMatch[static_cast<std::size_t>(i)];
        const double before = i > 0 ? gridMatch[static_cast<std::size_t>(i - 1)] : -1.0;
        const double after = i + 1 < count ? gridMatch[static_cast<std::size_t>(i + 1)] : -1.0;
        if (before > raw || after > raw)
            continue;
        bool uncut = i > 0 && i + 1 < count &&
                     grid[static_cast<std::size_t>(i + 1)] - grid[static_cast<std::size_t>(i - 1)] < 2.5 * step;
        const double bend = 2.0 * raw - before - after;
        const double height = uncut && bend > 0.0 ? raw + 0.125 * (after - before) * (after - before) / bend : raw;
        double value = pulled(place, height);
        for (int j = 0; j < kKeep; ++j) {
            const auto slot = static_cast<std::size_t>(j);
            if (value > peakValue[slot]) {
                std::swap(value, peakValue[slot]);
                std::swap(place, peaks[slot]);
                std::swap(raw, peakMatch[slot]);
                std::swap(uncut, peakUncut[slot]);
            }
        }
    }
    double whole = 0.0;
    for (int j = 0; j < kKeep; ++j) {
        if (peakValue[static_cast<std::size_t>(j)] < -1.0e299)
            continue;
        // Each peak is found by correlation alone, as a pull would move it off the tone's phase toward the target
        // and, birth after birth, bend the pitch.
        // The search's edge is taken only where nothing inside it matches better: the grid sees a tone its step is a
        // multiple of as a slope, best at the edge, with every peak inside.
        const double coarse = peaks[static_cast<std::size_t>(j)], coarseMatch = peakMatch[static_cast<std::size_t>(j)];
        double x = coarse;
        double mx = coarse > from && coarse < to ? coarseMatch : -1.0;
        double fine = step;
        for (int pass = 0; pass < 3; ++pass) {
            fine *= 0.25;
            const double centre = std::clamp(x, from + 4.0 * fine, to - 4.0 * fine);
            std::array<double, kBatch> around{}, aroundMatch{};
            int n = 0;
            for (int i = -4; i <= 4; ++i) {
                const double c = centre + fine * i;
                if (c <= from || c >= to || std::abs(c - x) < 0.75 * fine || std::abs(c - ref) < near)
                    continue;
                around[static_cast<std::size_t>(n++)] = c;
            }
            matchAll(around.data(), n, aroundMatch.data());
            for (int i = 0; i < n; ++i)
                if (const double m = aroundMatch[static_cast<std::size_t>(i)]; m > mx) {
                    x = around[static_cast<std::size_t>(i)];
                    mx = m;
                }
        }
        // The peak between the last lattice's points, from the parabola through them.
        const double below = std::clamp(x - fine, from, to), above = std::clamp(x + fine, from, to);
        const std::array<double, 2> pair{below, above};
        std::array<double, 2> pairMatch{};
        matchAll(pair.data(), 2, pairMatch.data());
        const double mb = pairMatch[0], ma = pairMatch[1];
        const double curve = mb - 2.0 * mx + ma;
        if (curve < 0.0 && below < x && above > x) {
            const double c = std::clamp(x + 0.5 * fine * (mb - ma) / curve, below, above);
            if (const double m = match(c); m > mx && std::abs(c - ref) >= near) {
                x = c;
                mx = m;
            }
        }
        if (coarseMatch > mx) {
            x = coarse;
            mx = coarseMatch;
        }
        peaks[static_cast<std::size_t>(j)] = x;
        peakMatch[static_cast<std::size_t>(j)] = mx;
        peakUncut[static_cast<std::size_t>(j)] = peakUncut[static_cast<std::size_t>(j)] && x > from && x < to;
        if (peakUncut[static_cast<std::size_t>(j)])
            whole = std::max(whole, mx);
    }
    // Where a whole cycle fits, what the search's edge or the continuation cuts off is the slope of one, out of phase.
    const bool fits = whole > kGrainAlignWhole;
    const double most = fits ? whole : 1.0;
    double best = target, bestValue = -1.0e300;
    score = 0.0;
    if (ref >= from && ref <= to && std::abs(ref - target) <= onward) {
        best = ref;
        score = 1.0;
        bestValue = pulled(ref, score);
    }
    for (int j = 0; j < kKeep; ++j) {
        const auto slot = static_cast<std::size_t>(j);
        if (peakValue[slot] < -1.0e299 || (fits && !peakUncut[slot]))
            continue;
        if (const double value = pulled(peaks[slot], peakMatch[slot] / most); value > bestValue) {
            bestValue = value;
            best = peaks[slot];
            score = peakMatch[slot];
        }
    }
    if (bestValue < -1.0e299) {
        score = match(target);
        return target;
    }
    return best;
}

} // namespace hba::dsp
