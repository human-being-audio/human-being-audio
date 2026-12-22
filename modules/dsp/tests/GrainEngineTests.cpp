// SPDX-License-Identifier: GPL-3.0-or-later
// Granular (hba/dsp/grain_engine.h) and its laws (hba/dsp/grain_law.h): a hit keeps its onset, attack and level with
// nothing before it, the pitch holds at every speed, the head may jump, turn and hold without a click, and the
// caller's contract (calls of any size, a live view, -0, mono) holds.
#include "SampleEngineRig.h"
#include "SampleHits.h"
#include "SampleMoves.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/core/sample_engine_params.h>
#include <hba/core/test/sweep.h>
#include <hba/dsp/grain_engine.h>
#include <hba/dsp/grain_law.h>
#include <hba/dsp/sample_onsets.h>
#include <hba/dsp/sample_reader.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <tuple>
#include <vector>

using Catch::Approx;
using namespace hba::dsp;
using namespace hba::dsp::test;

namespace {

constexpr double kRate = 48000.0;
constexpr std::array<GrainTaper, 4> kTapers{GrainTaper::smooth, GrainTaper::sharp, GrainTaper::pluck,
                                            GrainTaper::swell};

std::size_t frames(double seconds, double rate = kRate) { return static_cast<std::size_t>(seconds * rate); }

// The largest second difference in y[from, to): a step or a kink stands out of a smooth signal's.
double roughness(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double worst = 0.0;
    for (std::size_t i = std::max<std::size_t>(from, 2); i < to && i < y.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(y[i]) - 2.0 * static_cast<double>(y[i - 1]) +
                                         static_cast<double>(y[i - 2])));
    return worst;
}

// How many grains sounded, summed over every sample of a take: the engine's work.
template <class Each>
double grainWork(Rig<GrainEngine>& rig, const SampleView& view, SampleHead head, std::size_t n, int chunk, Each each) {
    double work = 0.0;
    rig.play(view, head, n, chunk, false, [&](int call, std::size_t at, SampleView& v, SampleHead& h) {
        work += rig.engine->sounding() * chunk;
        each(call, at, v, h);
    });
    return work;
}

// The first sample at or above `fraction` of y's peak.
std::size_t firstAbove(const std::vector<float>& y, double fraction) {
    const double p = peakAbs(y, 0, y.size());
    for (std::size_t i = 0; i < y.size(); ++i)
        if (std::abs(y[i]) >= fraction * p)
            return i;
    return y.size();
}

// A quiet 220 Hz tone at 0.01 with a loud snare from 1.5 s: before a head reaches the snare, the tone alone.
std::vector<float> toneBeforeHit(double rate) {
    std::vector<float> x(frames(2.5, rate));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] =
            static_cast<float>(0.01 * std::sin(2.0 * 3.14159265358979323846 * 220.0 * static_cast<double>(i) / rate));
    addHit(x, frames(1.5, rate), rate, Hit::snare, 7);
    return x;
}

// A 0.8 sine at `hz` starting abruptly at 50 ms and decaying over `decay` seconds, silent after 14 ms: all of it within
// an attack's hold, so nothing but the attack plays it.
std::vector<float> burst(double hz, double rate, double decay) {
    std::vector<float> x(frames(0.4, rate), 0.0f);
    const std::size_t from = frames(0.05, rate);
    for (std::size_t m = 0; m < frames(0.014, rate); ++m) {
        const double t = static_cast<double>(m) / rate;
        x[from + m] = static_cast<float>(0.8 * std::sin(2.0 * 3.14159265358979323846 * hz * t) * std::exp(-t / decay));
    }
    return x;
}

} // namespace

TEST_CASE("Grain windows are their formulas, peak where they say and fade to nothing", "[dsp][sample][grain]") {
    const GrainWindows& w = GrainWindows::shared();
    for (const GrainTaper t : kTapers) {
        CAPTURE(static_cast<int>(t));
        double worst = 0.0;
        for (int i = 0; i <= 4000; ++i) {
            const double x = i / 4000.0;
            worst = std::max(worst, std::abs(w.at(t, x) - GrainWindows::exact(t, x)));
        }
        CHECK(worst < 3.0e-4); // -70 dB: linear between 1024 points
        CHECK(GrainWindows::exact(t, GrainWindows::peak(t)) == Approx(1.0).margin(1.0e-12));
        CHECK(GrainWindows::exact(t, GrainWindows::peak(t) * 0.5) < 1.0);
        CHECK(w.at(t, 0.0) == 0.0);
        CHECK(w.at(t, 1.0) == 0.0);
        CHECK(w.at(t, 1.0e-6) < 1.0e-3);
        CHECK(w.at(t, 1.0 - 1.0e-6) < 1.0e-3);
    }
    // Smooth's windows at Density 2 sum to one wherever they overlap.
    for (int i = 0; i <= 100; ++i) {
        const double x = i / 200.0;
        CHECK(GrainWindows::exact(GrainTaper::smooth, x) + GrainWindows::exact(GrainTaper::smooth, x + 0.5) ==
              Approx(1.0).margin(1.0e-12));
    }
}

TEST_CASE("Taps fall by their decay, and their sum keeps the level between in step and apart", "[dsp][sample][grain]") {
    CHECK(grainTapGain(0) == 1.0);
    CHECK(grainTapGain(3) == Approx(0.343));
    CHECK(grainTapOffset(2, 0.5, 48000.0) == Approx(2.0 * 0.5 * kGrainTapSpanSeconds * 48000.0));
    CHECK(grainTapOffset(2, 7.0, 48000.0) == grainTapOffset(2, 1.0, 48000.0));
    CHECK(grainTapNormalisation(1) == Approx(1.0));
    for (int taps = 1; taps <= kGrainMaxTaps; ++taps) {
        double sum = 0.0, squares = 0.0;
        for (int k = 0; k < taps; ++k) {
            sum += grainTapGain(k);
            squares += grainTapGain(k) * grainTapGain(k);
        }
        const double n = grainTapNormalisation(taps);
        const double inStep = toDb(sum * n), apart = toDb(std::sqrt(squares) * n);
        CAPTURE(taps, inStep, apart);
        CHECK(inStep >= 0.0);
        CHECK(apart <= 0.0);
        CHECK(inStep == Approx(-apart).margin(1.0e-9));
        CHECK(inStep < 3.6);
    }
}

TEST_CASE("A hit's copies through the taps add up as they line up: in step, apart and out of phase",
          "[dsp][sample][grain]") {
    // A 1 kHz tone at 48 kHz under a flat attack: a period is 48 samples and its peak falls on one.
    constexpr int span = 480, before = 480;
    std::vector<float> envelope(span, 1.0f), left(before + span), right(before + span);
    for (int i = 0; i < before + span; ++i)
        left[static_cast<std::size_t>(i)] = right[static_cast<std::size_t>(i)] =
            static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * static_cast<double>(i) / 48.0));
    std::array<GrainTapCopy, kGrainMaxTaps> copies{};
    double gains = 0.0;
    for (int k = 0; k < kGrainMaxTaps; ++k) {
        copies[static_cast<std::size_t>(k)] = {k, 0, 0};
        gains += grainTapGain(k);
    }
    const auto peak = [&](const GrainTapCopy* c, int count, int length = span) {
        return grainTapAttackPeak(envelope.data(), left.data(), right.data(), before, length, c, count);
    };
    CHECK(peak(copies.data(), kGrainMaxTaps) == Approx(gains).epsilon(1.0e-6));
    // Each further from the last than an attack lasts sounds alone.
    for (int k = 0; k < kGrainMaxTaps; ++k)
        copies[static_cast<std::size_t>(k)] = {k, k * span, k * span};
    CHECK(peak(copies.data(), kGrainMaxTaps) == Approx(1.0).epsilon(1.0e-6));
    // Held in a loop: tap 1 starts with tap 0, reading half a period behind it.
    const std::array<GrainTapCopy, 2> opposed{GrainTapCopy{0, 0, 0}, GrainTapCopy{1, 0, 24}};
    CHECK(peak(opposed.data(), 2) == Approx(1.0 - grainTapGain(1)).margin(1.0e-6));
    // One copy, or nothing measured, is as loud as itself.
    CHECK(peak(opposed.data(), 1) == 1.0);
    CHECK(peak(opposed.data(), 2, 0) == 1.0);
}

TEST_CASE("Overlapping grains are summed to their windows' level, in step or apart", "[dsp][sample][grain]") {
    // In step: the windows' sum, at least one.
    CHECK(grainOverlapNormaliser(2.0, 2.0, 1.0) == Approx(2.0));
    CHECK(grainOverlapNormaliser(0.5, 0.25, 1.0) == Approx(1.0));
    // Apart: the root of the squares' sum, scaled so a level under one keeps its shape.
    CHECK(grainOverlapNormaliser(2.0, 2.0, 0.0) == Approx(std::sqrt(2.0)));
    CHECK(grainOverlapNormaliser(0.5, 0.25, 0.0) == Approx(1.0));
    CHECK(grainOverlapNormaliser(0.0, 0.0, 1.0) == 1.0);
}

TEST_CASE("A grain's pan keeps its power and is unity at the centre", "[dsp][sample][grain]") {
    for (double spread : {0.0, 0.3, 1.0})
        for (double u = -1.0; u <= 1.0; u += 0.125) {
            const GrainPan p = grainPan(spread, u);
            CHECK(p.left * p.left + p.right * p.right == Approx(2.0));
            CHECK(p.left >= -1.0e-12);
            CHECK(p.right >= -1.0e-12);
        }
    const GrainPan centre = grainPan(1.0, 0.0);
    CHECK(centre.left == Approx(1.0));
    CHECK(centre.right == Approx(1.0));
    const GrainPan none = grainPan(0.0, 1.0);
    CHECK(none.left == Approx(1.0));
    const GrainPan hard = grainPan(1.0, 1.0);
    CHECK(hard.left == Approx(0.0).margin(1.0e-12));
}

TEST_CASE("Smooth finds the start that lines a tone up nearest the target, inside the view and its bounds",
          "[dsp][sample][grain]") {
    const auto x = sine(220.0, kRate, 0.5);
    SampleView v = monoView(x, kRate);
    v.first = 4000;
    const double period = kRate / 220.0;
    const double lo = static_cast<double>(v.first);
    double score = 0.0;
    // The continuation within `keep` of the target is kept.
    CHECK(grainAlignedStart(v, 1, 9000.3, 9000.6, 576.0, 1.0, lo, 20000.0, 0.0, 1.0, score) == 9000.3);
    CHECK(score > 0.999);
    // Further off it is passed over for a whole period from it, the one nearest the target.
    for (double target : {9037.3, 9150.0, 8890.0, 9500.0}) {
        CAPTURE(target);
        const double moved = grainAlignedStart(v, 1, 9000.3, target, 576.0, 1.0, lo, 20000.0, 0.0, 1.0, score);
        const double periods = (moved - 9000.3) / period;
        const double whole = std::round((target - 9000.3) / period);
        const double nearest = whole != 0.0 ? whole : target > 9000.3 ? 1.0 : -1.0;
        CHECK(std::abs(periods - nearest) * period < 0.1);
        CHECK(score > 0.999);
    }
    // Never outside [lo, hi], and never before first, however far the target.
    for (double target : {-5000.0, 4010.0, 30000.0}) {
        const double at = grainAlignedStart(v, 1, 9000.3, target, 576.0, 1.0, lo, 20000.0, 0.0, 1.0, score);
        CHECK(at >= lo);
        CHECK(at <= 20000.0);
    }
    // Backwards, reading down toward first: what it lines up with never reaches below it.
    std::vector<float> guarded = x;
    for (std::size_t i = 0; i < v.first; ++i)
        guarded[i] = std::numeric_limits<float>::quiet_NaN();
    SampleView g = monoView(guarded, kRate);
    g.first = v.first;
    const double back = grainAlignedStart(g, -1, 4300.0, 4250.0, 576.0, 1.0, 4100.0, 20000.0, 0.0, 1.0, score);
    CHECK(std::isfinite(back));
    CHECK(std::isfinite(score));
    // Noise lines up with nothing: the start stays near the target.
    std::vector<float> noise(x.size());
    Noise n{5};
    for (auto& s : noise)
        s = static_cast<float>(0.5 * n.next());
    const SampleView nv = monoView(noise, kRate);
    double drift = 0.0;
    for (int i = 0; i < 50; ++i) {
        const double target = 6000.0 + 200.0 * i;
        drift += grainAlignedStart(nv, 1, target + 300.0, target, 576.0, 1.0, lo, 20000.0, 0.0, 1.0, score) - target;
    }
    CHECK(std::abs(drift / 50.0) < 100.0);
}

TEST_CASE("Granular clamps to the rows every product offers", "[dsp][sample][grain]") {
    using hba::core::SampleField;
    using hba::core::sampleRange;
    CHECK(static_cast<double>(sampleRange(SampleField::size).min) == kGrainSizeMinMs);
    CHECK(static_cast<double>(sampleRange(SampleField::size).max) == kGrainSizeMaxMs);
    CHECK(static_cast<double>(sampleRange(SampleField::density).min) == kGrainDensityMin);
    CHECK(static_cast<double>(sampleRange(SampleField::density).max) == kGrainDensityMax);
    CHECK(static_cast<int>(sampleRange(SampleField::taps).max) + 1 == kGrainMaxTaps);
    CHECK(static_cast<int>(sampleRange(SampleField::taper).max) + 1 == kGrainTaperCount);
    CHECK(hba::core::kGrainTaperLabels.size() == static_cast<std::size_t>(kGrainTaperCount));
    for (SampleField f : {SampleField::jitter, SampleField::spread, SampleField::smooth, SampleField::spacing}) {
        CHECK(sampleRange(f).min == 0.0f);
        CHECK(sampleRange(f).max == 1.0f);
    }
    const GrainEngine::Params defaults{};
    CHECK(static_cast<double>(sampleRange(SampleField::size).def) == defaults.size);
    CHECK(static_cast<double>(sampleRange(SampleField::density).def) == defaults.density);
    CHECK(static_cast<double>(sampleRange(SampleField::jitter).def) == Approx(defaults.jitter));
    CHECK(static_cast<double>(sampleRange(SampleField::spread).def) == defaults.spread);
    CHECK(static_cast<double>(sampleRange(SampleField::smooth).def) == defaults.smooth);
    CHECK(static_cast<double>(sampleRange(SampleField::spacing).def) == defaults.spacing);
    CHECK(static_cast<int>(sampleRange(SampleField::taps).def) + 1 == defaults.taps);
    CHECK(static_cast<int>(sampleRange(SampleField::taper).def) == static_cast<int>(defaults.taper));
}

TEST_CASE("Granular at its defaults plays the file as a plain read does", "[dsp][sample][grain]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    Rig<GrainEngine> rig;
    const Take t = rig.play(v, {0.0, 1.0}, v.frames);
    for (const auto* side : {&t.left, &t.right}) {
        const std::vector<float>& x = side == &t.left ? loop.left : loop.right;
        double error = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
            error += std::pow(static_cast<double>((*side)[i]) - static_cast<double>(x[i]), 2.0);
        const double level = rms(x.data(), 0, x.size());
        CAPTURE(toDb(rms(side->data(), 0, side->size()) / level),
                toDb(std::sqrt(error / static_cast<double>(x.size())) / level));
        CHECK(std::abs(toDb(rms(side->data(), 0, side->size()) / level)) < 0.1);
        CHECK(toDb(std::sqrt(error / static_cast<double>(x.size())) / level) < -40.0);
    }
}

TEST_CASE("Granular keeps a hit's onset, attack and level with nothing before it", "[dsp][sample][grain]") {
    SampleReader reader;
    reader.prepare();
    // Each hit by six seeds of its noise and the engine's draws: a hit's body is noise as much as tone, so its level
    // is the six takes' power together.
    constexpr std::uint32_t kSeeds = 6;
    for (const Hit hit : kHits) {
        // Seconds of file the body lasts (the hat has none past its attack).
        const double body = hit == Hit::kick ? 0.3 : hit == Hit::snare ? 0.2 : 0.0;
        for (const auto& [step, pitch] : {std::pair{1.0, 1.0}, std::pair{0.5, 1.0}, std::pair{0.25, 1.0},
                                          std::pair{1.0, 1.5}, std::pair{0.5, 0.75}}) {
            CAPTURE(hitName(hit), step, pitch);
            double power = 0.0, referencePower = 0.0;
            for (std::uint32_t seed = 1; seed <= kSeeds; ++seed) {
                CAPTURE(seed);
                const auto x = hitFile(hit, kRate, 0.05, 0.6, seed);
                const SampleView v = monoView(x, kRate);
                const double onset = 0.05 * kRate;
                Rig<GrainEngine> rig;
                rig.pitch = pitch;
                rig.seed = seed;
                const auto n = static_cast<std::size_t>(static_cast<double>(x.size()) / step);
                const Take t = rig.play(v, {0.0, step}, n);
                const auto tOn = static_cast<std::size_t>(onset / step);
                const double peak = peakAbs(t.left, tOn, tOn + frames(0.012));
                // The attack as the file read at the played pitch: pitched up, its top is filtered off.
                const double rho = pitch;
                double filePeak = 0.0;
                for (std::size_t i = 0; i < frames(0.012); ++i) {
                    float l = 0.0f, r = 0.0f;
                    reader.read(v, onset + static_cast<double>(i) * rho, rho, l, r);
                    filePeak = std::max(filePeak, static_cast<double>(std::abs(l)));
                }
                const double preEcho = peakAbs(t.left, 0, tOn - frames(0.001));
                const double onsetError =
                    (static_cast<double>(firstAbove(t.left, 0.1)) - static_cast<double>(firstAbove(x, 0.1)) / step) /
                    kRate * 1000.0;
                CAPTURE(toDb(peak / filePeak), toDb(preEcho / peak), onsetError);
                CHECK(std::abs(toDb(peak / filePeak)) < 1.0);
                CHECK(toDb(preEcho / peak) < -40.0);
                CHECK(std::abs(onsetError) < 1.0);
                // The body against the file read where the head is, from a grain after the head has passed what
                // the attack played.
                const auto from = tOn +
                                  static_cast<std::size_t>((kAttackHoldSeconds + kAttackFadeSeconds) * kRate *
                                                           std::max(1.0, rho / step)) +
                                  frames(0.04);
                const auto to = std::max(from, tOn + static_cast<std::size_t>(body * kRate / step));
                for (std::size_t i = from; i < to; ++i) {
                    float l = 0.0f, r = 0.0f;
                    reader.read(v, onset + static_cast<double>(i - tOn) * step, rho, l, r);
                    power += static_cast<double>(t.left[i]) * static_cast<double>(t.left[i]);
                    referencePower += static_cast<double>(l) * static_cast<double>(l);
                }
            }
            const double level = referencePower > 0.0 ? 10.0 * std::log10(power / referencePower) : 0.0;
            CAPTURE(level);
            CHECK(std::abs(level) < 0.5);
        }
    }
}

namespace {
// One source's hits at every rate, step, Taps and Spacing: a test a source, so each keeps well inside a test's time
// under the sanitizers.
void tapsPeakWhereOneDoes(int source) {
    constexpr double fileRate = 48000.0;
    const std::array spacings{0.0, 0.001, 0.004, 0.02, 0.1, 0.3};
    const auto x = source == 2 ? hitFile(Hit::hat, fileRate, 0.05, 0.4)
                               : burst(source == 0 ? 70.0 : 1100.0, fileRate, source == 0 ? 0.006 : 0.003);
    const SampleView v = monoView(x, fileRate);
    for (const double rate : hba::core::test::sweep({48000.0, 44100.0, 192000.0}))
        for (const auto& [step, pitch] : {std::pair{1.0, 1.0}, std::pair{0.5, 1.5}, std::pair{-1.0, 1.0}}) {
            const double speed = std::abs(step) * fileRate / rate;
            const auto n = static_cast<std::size_t>(static_cast<double>(x.size()) / speed);
            const SampleHead head{step > 0.0 ? 0.0 : static_cast<double>(x.size() - 1), step * fileRate / rate};
            Rig<GrainEngine> one(rate);
            one.pitch = pitch;
            const double reference = peakAbs(one.play(v, head, n).left, 0, n);
            for (const int taps : {2, kGrainMaxTaps})
                for (const double spacing : spacings) {
                    CAPTURE(rate, source, step, pitch, taps, spacing);
                    Rig<GrainEngine> rig(rate);
                    rig.pitch = pitch;
                    rig.params.taps = taps;
                    rig.params.spacing = spacing;
                    const double db = toDb(peakAbs(rig.play(v, head, n).left, 0, n) / reference);
                    CAPTURE(db);
                    // Above 48 kHz a broadband hit's copies are measured every rate / 48 kHz samples, and pitched up
                    // its top peaks between them: within 1 dB (grainTapAttackPeak).
                    const bool between = source == 2 && spacing > 0.0 && spacing < 0.1 && rate != fileRate;
                    CHECK(std::abs(db) < (between ? 1.0 : 0.5));
                }
        }
}
} // namespace

TEST_CASE("A low hit peaks where Taps 1 plays it at every Taps and Spacing, in step, apart and between",
          "[dsp][sample][grain]") {
    tapsPeakWhereOneDoes(0);
}

TEST_CASE("A high hit peaks where Taps 1 plays it at every Taps and Spacing, in step, apart and between",
          "[dsp][sample][grain]") {
    tapsPeakWhereOneDoes(1);
}

TEST_CASE("A hat peaks where Taps 1 plays it at every Taps and Spacing, in step, apart and between",
          "[dsp][sample][grain]") {
    tapsPeakWhereOneDoes(2);
}

TEST_CASE("A hit keeps its peak while Taps and Spacing move under it", "[dsp][sample][grain]") {
    const auto x = burst(70.0, kRate, 0.006);
    const SampleView v = monoView(x, kRate);
    Rig<GrainEngine> one;
    const double reference = peakAbs(one.play(v, {0.0, 1.0}, x.size()).left, 0, x.size());
    // From 2.5 ms after the onset: taps that join a hit sounding, and taps that leave it.
    for (const auto& [from, to, spacingFrom, spacingTo] :
         {std::tuple{kGrainMaxTaps, 1, 0.3, 0.3}, std::tuple{1, kGrainMaxTaps, 0.3, 0.3},
          std::tuple{kGrainMaxTaps, kGrainMaxTaps, 0.3, 0.0}, std::tuple{kGrainMaxTaps, kGrainMaxTaps, 0.0, 0.3},
          std::tuple{kGrainMaxTaps, 1, 0.0, 0.0}, std::tuple{1, kGrainMaxTaps, 0.0, 0.0}}) {
        CAPTURE(from, to, spacingFrom, spacingTo);
        Rig<GrainEngine> rig;
        rig.params.taps = from;
        rig.params.spacing = spacingFrom;
        const Take t = rig.play(v, {0.0, 1.0}, x.size(), 32, false, [&](int, std::size_t at, SampleView&, SampleHead&) {
            if (at >= frames(0.0525)) {
                rig.params.taps = to;
                rig.params.spacing = spacingTo;
            }
        });
        const double db = toDb(peakAbs(t.left, 0, t.left.size()) / reference);
        CAPTURE(db);
        CHECK(std::abs(db) < 0.5);
    }
}

TEST_CASE("Granular holds the pitch at every speed, and at a standstill", "[dsp][sample][grain]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    for (double step : {0.0, 0.25, 0.5, 1.0, 2.0, 4.0, -1.0, -0.5}) {
        for (double pitch : {1.0, 0.5, 1.5}) {
            CAPTURE(step, pitch);
            Rig<GrainEngine> rig;
            rig.pitch = pitch;
            const Take t = rig.play(v, {kRate * 2.5, step}, frames(0.5));
            const double hz = strongest(t.left, frames(0.1), t.left.size(), 220.0 * pitch, kRate);
            CHECK(hz == Approx(220.0 * pitch).epsilon(0.001));
            CHECK(std::abs(toDb(toneLevel(t.left, frames(0.1), t.left.size(), hz, kRate) / 0.5)) < 0.5);
        }
    }
}

TEST_CASE("Granular keeps a bass note's pitch and purity slowed, pitched or at a standstill", "[dsp][sample][grain]") {
    // How far a take's tone is from the note asked for, in cents, and what it plays besides that tone, in dB under it.
    struct Heard {
        double cents, rest;
    };
    const auto hear = [](double hz, double step, double pitch, double size, double jitter) {
        const auto tone = sine(hz, kRate, 6.0);
        Rig<GrainEngine> rig;
        rig.params.size = size;
        rig.params.jitter = jitter;
        rig.pitch = pitch;
        const Take t = rig.play(monoView(tone, kRate), {kRate * (step < 0.0 ? 3.5 : 0.5), step}, frames(2.2));
        // One sample in 16 holds these tones, and costs a sixteenth to measure.
        std::vector<float> y;
        for (std::size_t i = frames(0.1); i < t.left.size(); i += 16)
            y.push_back(t.left[i]);
        const double heard = strongest(y, 0, y.size(), hz * pitch, kRate / 16.0);
        const double level = toneLevel(y, 0, y.size(), heard, kRate / 16.0);
        double all = 0.0;
        for (const float v : y)
            all += static_cast<double>(v) * static_cast<double>(v);
        const double rest = std::max(1.0e-12, all / static_cast<double>(y.size()) - 0.5 * level * level);
        return Heard{1200.0 * std::log2(heard / (hz * pitch)), 10.0 * std::log10(rest / (0.5 * level * level))};
    };
    constexpr std::array<std::pair<double, double>, 4> kReads{
        {{0.5, 1.0}, {1.0, 1.4983}, {1.0, 0.6674}, {-1.0, 1.4983}}};
    for (const double hz : {41.2, 55.0, 82.4, 110.0, 220.0})
        for (const auto& [step, pitch] : kReads) {
            const auto low = hear(hz, step, pitch, 30.0, 0.0);
            CAPTURE(hz, step, pitch, low.cents, low.rest);
            CHECK(std::abs(low.cents) < 5.0);
            CHECK(low.rest < (hz < 50.0 ? -10.0 : -20.0));
        }
    // A head that stays has half the search, as no grain starts before where it began: a cycle fits from 71 Hz up. At
    // the Size and Jitter the instruments open with, too.
    for (const double hz : {82.4, 110.0, 146.8, 220.0})
        for (const double pitch : {1.0, 1.4983, 0.6674})
            for (const auto& [size, jitter] : {std::pair{30.0, 0.0}, std::pair{40.0, 0.03}}) {
                const auto still = hear(hz, 0.0, pitch, size, jitter);
                CAPTURE(hz, pitch, size, still.cents, still.rest);
                CHECK(std::abs(still.cents) < 5.0);
                CHECK(still.rest < -20.0);
            }
}

TEST_CASE("Granular lines up a treble tone at every multiple of its template's and its grid's rate",
          "[dsp][sample][grain]") {
    // Evenly spaced, a template matches a tone at a multiple of half its rate at any start, and the search's grid sees
    // one at a multiple of its own rate as a slope with its best start at the edge.
    const double search = kGrainSearchSeconds * kRate;
    // `far` puts the grain playing on out of the search's reach, where nothing but a peak it finds lines up.
    const auto worst = [search](double hz, double spacing, bool far) {
        const auto tone = sine(hz, kRate, 1.0);
        const SampleView v = monoView(tone, kRate);
        Noise drawn{7};
        double out = 0.0;
        for (int i = 0; i < 40; ++i) {
            const double ref = 22000.0 + 8000.0 * drawn.next();
            const double away = 600.0 * drawn.next();
            const double target = ref + away + (far ? std::copysign(search, away) : 0.0);
            double score = 0.0;
            const double start = grainAlignedStart(v, 1, ref, target, search, 1.0, 0.0, 46000.0, 0.0, 1.0, score,
                                                   nullptr, spacing, search);
            const double cycles = (start - ref) * hz / kRate;
            out = std::max(out, 360.0 * std::abs(cycles - std::round(cycles)));
        }
        return out;
    };
    for (const double spacing : {4.5, 9.0, 18.0})
        for (double hz = 0.5 * kRate / spacing; hz < 12000.0; hz += 0.5 * kRate / spacing) {
            const double degrees = worst(hz, spacing, false);
            CAPTURE(spacing, hz, degrees);
            CHECK(degrees < 20.0);
        }
    for (const double near : {1.003, 1.01, 1.015})
        for (int k = 2; k < 13; ++k) {
            const double hz = near * k * 24.0 / (2.0 * kGrainSearchSeconds), degrees = worst(hz, 9.0, true);
            CAPTURE(hz, degrees);
            CHECK(degrees < 30.0);
        }
    // And what is heard of it at the Size and Jitter the instruments open with.
    for (const double hz : {2600.0, 8000.0 / 3.0, 16000.0 / 3.0, 8000.0}) {
        const auto tone = sine(hz, kRate, 4.0);
        Rig<GrainEngine> rig;
        const Take t = rig.play(monoView(tone, kRate), {kRate, 0.5}, frames(1.5));
        const double level = toneLevel(t.left, frames(0.1), frames(1.4), hz, kRate);
        CAPTURE(hz, level);
        CHECK(level == Approx(0.5).margin(0.005));
    }
}

TEST_CASE("Smooth leaves the jitter the player asks for", "[dsp][sample][grain]") {
    // Noise, which nothing but the grain playing on lines up with: were that taken wherever the widened search reaches
    // it, the grains would follow each other and not their jitter.
    std::vector<float> noise(frames(9.0));
    Noise n{5}, drawn{9};
    for (auto& s : noise)
        s = static_cast<float>(0.4 * n.next());
    const SampleView v = monoView(noise, kRate);
    constexpr double kLen = 0.12 * kRate, kHop = 0.5 * kLen;
    const double search = kGrainSearchSeconds * kRate;
    double ref = 60000.0, both = 0.0, asked = 0.0, got = 0.0;
    for (double head = ref + 0.5 * kHop; head < 350000.0; head += 0.5 * kHop) {
        const double jitter = 0.5 * kLen * drawn.next();
        double score = 0.0;
        ref = grainAlignedStart(v, 1, ref + kHop, head + jitter, std::max(search, 2.0 * std::abs(jitter)), 1.0, 0.0,
                                420000.0, 0.0, std::abs(jitter) + 1.0, score, nullptr, 9.0, search);
        both += (ref - head) * jitter;
        asked += jitter * jitter;
        got += (ref - head) * (ref - head);
    }
    CHECK(both / std::sqrt(asked * got) > 0.7);
}

TEST_CASE("Granular's grain fades sum to one at Smooth 1, every Taper", "[dsp][sample][grain]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    for (const GrainTaper taper : kTapers) {
        // Smooth's and Sharp's windows cover from Density 2; Pluck's and Swell's, steeper on one side, from 3.
        const bool steep = taper == GrainTaper::pluck || taper == GrainTaper::swell;
        for (double density : {steep ? 3.0 : 2.0, 4.0}) {
            CAPTURE(static_cast<int>(taper), density);
            Rig<GrainEngine> rig;
            rig.params.taper = taper;
            rig.params.density = density;
            const Take t = rig.play(v, {kRate * 1.0, 0.5}, frames(1.0));
            // Each period's peak, after the first grain: a fade that did not sum to one would move it.
            double lo = 1.0, hi = 0.0;
            const auto period = static_cast<std::size_t>(kRate / 220.0) + 1;
            for (std::size_t at = frames(0.1); at + period < t.left.size(); at += period) {
                const double p = peakAbs(t.left, at, at + period);
                lo = std::min(lo, p);
                hi = std::max(hi, p);
            }
            CAPTURE(toDb(lo / 0.5), toDb(hi / 0.5));
            CHECK(toDb(lo / 0.5) > -0.5);
            CHECK(toDb(hi / 0.5) < 0.5);
        }
    }
}

TEST_CASE("Granular's settings keep a tone's level, and Density 1 leaves gaps", "[dsp][sample][grain]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    struct Setting {
        GrainEngine::Params params;
        double lowest, highest; // dB
    };
    std::vector<Setting> settings;
    const auto with = [](auto change) {
        GrainEngine::Params p;
        change(p);
        return p;
    };
    settings.push_back({with([](auto& p) { p.size = 2.0; }), -1.0, 1.0});
    settings.push_back({with([](auto& p) { p.size = 250.0; }), -0.5, 0.5});
    settings.push_back({with([](auto& p) { p.density = 10.0; }), -1.0, 1.0});
    settings.push_back({with([](auto& p) { p.jitter = 1.0; }), -1.0, 1.0});
    settings.push_back({with([](auto& p) { p.spread = 1.0; }), -1.5, 0.5});
    settings.push_back({with([](auto& p) { p.taps = 8; }), -4.0, 4.0});
    settings.push_back({with([](auto& p) {
                            p.taps = 4;
                            p.spacing = 1.0;
                        }),
                        -4.0, 4.0});
    for (const auto& s : settings) {
        Rig<GrainEngine> rig;
        rig.params = s.params;
        const Take t = rig.play(v, {kRate * 2.0, 0.5}, frames(1.0));
        const double level = toDb(rms(t.left.data(), frames(0.3), t.left.size()) / (0.5 / std::sqrt(2.0)));
        CAPTURE(s.params.size, s.params.density, s.params.jitter, s.params.spread, s.params.taps, s.params.spacing,
                level);
        CHECK(level > s.lowest);
        CHECK(level < s.highest);
    }
    // Density 1: each grain alone, so the tone pulses down to nothing between them.
    Rig<GrainEngine> rig;
    rig.params.density = 1.0;
    rig.params.size = 100.0;
    const Take t = rig.play(v, {kRate * 2.0, 0.5}, frames(1.0));
    double quietest = 1.0;
    const auto period = static_cast<std::size_t>(kRate / 220.0) + 1;
    for (std::size_t at = frames(0.2); at + period < t.left.size(); at += period)
        quietest = std::min(quietest, peakAbs(t.left, at, at + period));
    CHECK(toDb(quietest / 0.5) < -20.0);
}

TEST_CASE("A call of one frame plays what a call of 32 does", "[dsp][sample][grain]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    for (double step : {1.0, 0.37, -0.8}) {
        CAPTURE(step);
        Rig<GrainEngine> a, b;
        a.params.jitter = b.params.jitter = 0.4;
        a.params.taps = b.params.taps = 3;
        a.params.spacing = b.params.spacing = 0.2;
        a.params.spread = b.params.spread = 0.5;
        a.pitch = b.pitch = 1.3;
        const SampleHead head{step > 0.0 ? 0.0 : kRate * 1.9, step};
        const Take one = a.play(v, head, frames(1.0), 1);
        const Take many = b.play(v, head, frames(1.0), 32);
        double worst = 0.0;
        for (std::size_t i = 0; i < one.left.size(); ++i)
            worst = std::max(worst, std::max(std::abs(static_cast<double>(one.left[i] - many.left[i])),
                                             std::abs(static_cast<double>(one.right[i] - many.right[i]))));
        CHECK(worst < 1.0e-5);
    }
}

TEST_CASE("Granular's seed decides every draw", "[dsp][sample][grain]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    const auto take = [&](std::uint32_t seed) {
        Rig<GrainEngine> rig;
        rig.seed = seed;
        rig.params.jitter = 0.6;
        rig.params.spread = 1.0;
        return rig.play(v, {kRate * 0.2, 0.5}, frames(0.5));
    };
    const Take a = take(7), b = take(7), c = take(8);
    CHECK(a.left == b.left);
    CHECK(a.right == b.right);
    CHECK(a.left != c.left);
}

TEST_CASE("Mono is the two sides' average, at one call", "[dsp][sample][grain]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    Rig<GrainEngine> a, b;
    a.params.jitter = b.params.jitter = 0.3;
    const Take stereo = a.play(v, {0.0, 0.6}, frames(1.0));
    const Take mono = b.play(v, {0.0, 0.6}, frames(1.0), 32, true);
    double worst = 0.0;
    for (std::size_t i = 0; i < mono.left.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(mono.left[i]) -
                                         0.5 * (static_cast<double>(stereo.left[i]) + stereo.right[i])));
    CHECK(worst < 1.0e-6);
}

TEST_CASE("A mono file at another rate sounds at its own pitch", "[dsp][sample][grain]") {
    for (double fileRate : {44100.0, 96000.0, 22050.0}) {
        CAPTURE(fileRate);
        const auto tone = sine(330.0, fileRate, 4.0);
        const SampleView v = monoView(tone, fileRate);
        Rig<GrainEngine> rig;
        const Take t = rig.play(v, {fileRate * 1.0, 0.7 * fileRate / kRate}, frames(0.5));
        const double hz = strongest(t.left, frames(0.1), t.left.size(), 330.0, kRate);
        CHECK(hz == Approx(330.0).epsilon(0.001));
        CHECK(std::abs(toDb(toneLevel(t.left, frames(0.1), t.left.size(), hz, kRate) / 0.5)) < 0.5);
    }
}

TEST_CASE("A tone that would fold back when pitched up is filtered out", "[dsp][sample][grain]") {
    // 9 kHz four times up is 36 kHz, which would fold back to 12 kHz.
    const auto tone = sine(9000.0, kRate, 2.0);
    const SampleView v = monoView(tone, kRate);
    for (double step : {1.0, 0.0}) {
        Rig<GrainEngine> rig;
        rig.pitch = 4.0;
        const Take t = rig.play(v, {kRate * 0.5, step}, frames(0.25));
        CAPTURE(step, toDb(rms(t.left.data(), 0, t.left.size()) / (0.5 / std::sqrt(2.0))));
        CHECK(toDb(rms(t.left.data(), 0, t.left.size()) / (0.5 / std::sqrt(2.0))) < -60.0);
    }
}

TEST_CASE("With octave levels made from the whole file, a loop cut at its end reads nothing past it",
          "[dsp][sample][grain]") {
    // Silence up to the cut at 12000, loud past it: a level made from the whole file holds that near the cut.
    std::vector<float> x(frames(0.5), 0.0f);
    for (std::size_t i = 12000; i < x.size(); ++i)
        x[i] = 0.8f;
    const Octaves o = octaves(x, 7);
    SampleView v = monoView(x, kRate);
    o.attach(v);
    v.frames = 12000;
    v.loopA = 4800.0;
    v.loopB = 12000.0;
    v.wrap = LoopWrap::loop;
    for (const double step : {0.5, 1.0, 2.0})
        for (const double semitones : {0.0, 12.0, 19.0, 36.0}) {
            CAPTURE(step, semitones);
            Rig<GrainEngine> rig;
            rig.pitch = std::exp2(semitones / 12.0);
            const Take t = rig.play(v, {0.0, step}, frames(1.0));
            CHECK(peakAbs(t.left, 0, t.left.size()) < 1.0e-6);
        }
}

TEST_CASE("Step -0 holds and reads backwards; +0 holds and reads forwards", "[dsp][sample][grain]") {
    const auto x = saw(110.0, kRate, 3.0);
    const SampleView v = monoView(x, kRate);
    for (double step : {0.0, -0.0}) {
        Rig<GrainEngine> rig;
        const Take t = rig.play(v, {kRate * 1.5, step}, frames(0.5));
        const double level = rms(t.left.data(), frames(0.1), t.left.size());
        const double skew = sawDirection(t.left, frames(0.1), t.left.size());
        const double fileSkew = sawDirection(x, 0, x.size());
        CAPTURE(std::signbit(step), level, skew, fileSkew);
        CHECK(level > 0.5 * rms(x.data(), 0, x.size()));
        const bool asFile = (skew < 0.0) == (fileSkew < 0.0);
        CHECK(asFile == !std::signbit(step));
    }
}

TEST_CASE("A steady tone holds its own level at the defaults, the head still or moving, from the file's start, its "
          "middle or an onset",
          "[dsp][sample][grain]") {
    for (const double hz : {110.0, 440.0, 2000.0}) {
        const std::vector<float> tone = sine(hz, kRate, 6.0);
        std::vector<float> late(frames(7.0), 0.0f); // silence, then the tone from an onset at 1 s
        std::copy(tone.begin(), tone.end(), late.begin() + static_cast<std::ptrdiff_t>(frames(1.0)));
        const SampleView fromZero = monoView(tone, kRate), onset = monoView(late, kRate);
        for (const double step : {0.0, 0.25, 1.0, 4.0})
            for (const int where : {0, 1, 2}) {
                CAPTURE(hz, step, where);
                Rig<GrainEngine> rig;
                const double at = where == 0 ? 0.0 : where == 1 ? kRate * 0.1 : kRate * 1.0;
                const Take t = rig.play(where == 2 ? onset : fromZero, {at, step}, frames(1.0));
                const double db = toDb(rms(t.left.data(), frames(0.3), frames(0.9)) / (0.5 / std::sqrt(2.0)));
                CAPTURE(db);
                CHECK(std::abs(db) < 1.0);
            }
    }
}

TEST_CASE("A head that stays holds what is where it is around an onset, forwards and backwards",
          "[dsp][sample][grain]") {
    // A quiet 220 Hz tone, then a loud 110 Hz one from an onset at 1 s. The head is on the onset closer to it than an
    // attack's lead and the room for the shortest grain and the stop before it (5 ms at 48 kHz): it holds the loud
    // tone forwards and the quiet one backwards. Further off it never reaches the onset and holds the tone it is in.
    constexpr double tau = 2.0 * 3.14159265358979323846;
    std::vector<float> x(frames(3.0));
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        x[i] = static_cast<float>(i < frames(1.0) ? 0.1 * std::sin(tau * 220.0 * t) : 0.5 * std::sin(tau * 110.0 * t));
    }
    const SampleView v = monoView(x, kRate);
    OnsetFinder finder;
    finder.prepare();
    const double onset = finder.next(v, kRate * 0.9, kRate * 1.1);
    REQUIRE(onset != OnsetFinder::kNone);
    for (const double pitch : {1.0, 2.0}) {
        const double on = 0.005 * kRate * pitch;
        for (const double step : {0.0, -0.0})
            for (const double ms : {-60.0, -20.0, -10.0, -7.0, -2.0, -1.0, 0.0, 1.0, 2.0, 5.0, 10.0, 20.0, 60.0}) {
                const double head = onset + ms * 1.0e-3 * kRate;
                const bool forwards = !std::signbit(step);
                const bool loud = forwards ? head >= onset - on : head > onset + on;
                CAPTURE(pitch, forwards, ms, loud);
                Rig<GrainEngine> rig;
                rig.pitch = pitch;
                const Take t = rig.play(v, {head, step}, frames(1.0));
                const double db =
                    toDb(rms(t.left.data(), frames(0.3), t.left.size()) / ((loud ? 0.5 : 0.1) / std::sqrt(2.0)));
                CAPTURE(db);
                CHECK(std::abs(db) < 1.0);
            }
    }
}

TEST_CASE("A grain stops before the hit ahead of it, however far its read reaches", "[dsp][sample][grain]") {
    // Size 250 ms read at up to 16 times the speed reaches seconds of file: the snare 0.9 s ahead of the head is
    // never heard early, the head held, moving toward it, or the pitch rising under grains already sounding. What
    // plays is the tone, at its level or, where grains cut short before the snare cross ones the normaliser takes for
    // apart, up to the root of two it allows them (grain_law.h); the snare read early is louder tenfold.
    const double bound = 0.01 * std::sqrt(2.0) * 1.03;
    for (const double rate : {48000.0, 192000.0}) {
        const std::vector<float> x = toneBeforeHit(rate);
        const SampleView v = monoView(x, rate);
        for (const double pitch : {4.0, 8.0, 16.0}) {
            CAPTURE(rate, pitch);
            Rig<GrainEngine> rig(rate);
            rig.params.size = 250.0;
            rig.pitch = pitch;
            const Take t = rig.play(v, {0.6 * rate, 0.0}, frames(1.0, rate));
            CHECK(peakAbs(t.left, 0, t.left.size()) < bound);
        }
        Rig<GrainEngine> rising(rate);
        rising.params.size = 250.0;
        const Take t = rising.play(
            v, {0.9 * rate, 0.0}, frames(1.0, rate), 32, false,
            [&](int call, std::size_t, SampleView&, SampleHead&) { rising.pitch = call % 8 < 4 ? 1.0 : 16.0; });
        CAPTURE(rate);
        CHECK(peakAbs(t.left, 0, t.left.size()) < bound);
    }
    const std::vector<float> x = toneBeforeHit(kRate);
    const SampleView v = monoView(x, kRate);
    for (const double step : {0.25, 1.0})
        for (const double pitch : {4.0, 8.0, 16.0}) {
            CAPTURE(step, pitch);
            Rig<GrainEngine> rig;
            rig.params.size = 250.0;
            rig.pitch = pitch;
            // Up to where the head is within the attack's lead of the snare, and a little more.
            const auto before = static_cast<std::size_t>((0.9 * kRate - 0.003 * kRate * step) / step);
            const Take t = rig.play(v, {0.6 * kRate, step}, before);
            CHECK(peakAbs(t.left, 0, t.left.size()) < bound);
        }
}

TEST_CASE("Round a loop shorter than a grain, a tone keeps its period at any pitch, forwards or backwards",
          "[dsp][sample][grain]") {
    // A tone whose period is the loop's length, between frames: the loop is seamless, and it sounds at the read's
    // speed however the head moves in it.
    constexpr double period = 100.8;
    std::vector<float> tone(frames(1.0));
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<float>(0.5 * std::sin(2.0 * 3.14159265358979323846 * static_cast<double>(i) / period));
    SampleView v = monoView(tone, kRate);
    v.loopA = 0.5 * kRate + 0.37;
    v.loopB = v.loopA + period;
    v.wrap = LoopWrap::loop;
    for (const double ratio : {0.75, 1.0, std::exp2(5.0 / 12.0), 2.0})
        for (const double step : {1.0, -1.0, 0.0, 0.3}) {
            CAPTURE(ratio, step);
            Rig<GrainEngine> rig;
            rig.pitch = ratio;
            const Take t = rig.play(v, {v.loopA + 30.0, step}, frames(0.5));
            CHECK(std::abs(meanPeriod(t.left, frames(0.1), t.left.size()) - period / ratio) < 0.02);
        }
}

TEST_CASE("Backwards from a view whose first is past zero, nothing before first is read", "[dsp][sample][grain]") {
    const Loop loop = hitLoop(kRate);
    std::vector<float> l = loop.left, r = loop.right;
    const std::size_t first = frames(0.5);
    for (std::size_t i = 0; i < first; ++i)
        l[i] = r[i] = std::numeric_limits<float>::quiet_NaN();
    SampleView v = stereoView(l, r, kRate);
    v.first = first;
    for (double jitter : {0.0, 1.0}) {
        for (int taps : {1, 4}) {
            CAPTURE(jitter, taps);
            Rig<GrainEngine> rig;
            rig.params.jitter = jitter;
            rig.params.taps = taps;
            rig.params.spacing = 1.0;
            const Take t = rig.play(v, {kRate * 1.2, -1.0}, frames(2.0));
            CHECK(allFinite(t, 4.0));
            // Past first (0.7 s in, and three taps' 0.75 s after) there is nothing left to read.
            const std::size_t after = frames(taps == 1 ? 0.8 : 1.55);
            CAPTURE(rms(t.left.data(), after, t.left.size()));
            CHECK(rms(t.left.data(), after, t.left.size()) < 1.0e-6);
        }
    }
}

TEST_CASE("A live view: frames given up by End and First are read only while a crossing fades",
          "[dsp][sample][grain]") {
    // What a move gives up is spoiled once a crossing (and the call it began in) has passed.
    const int calls = static_cast<int>(std::ceil(kGrainCrossSeconds * kRate / 32.0)) + 1;
    struct GivenUp {
        std::size_t from = 0, to = 0;
        int call = 0;
    };
    const auto spoil = [&](std::vector<GivenUp>& given, int call, std::vector<float>& l, std::vector<float>& r) {
        for (auto& g : given)
            if (g.to > g.from && call - g.call >= calls) {
                for (std::size_t i = g.from; i < g.to; ++i)
                    l[i] = r[i] = std::numeric_limits<float>::quiet_NaN();
                g.to = g.from;
            }
    };
    const Loop loop = hitLoop(kRate);
    for (const bool forward : {true, false}) {
        CAPTURE(forward);
        std::vector<float> l = loop.left, r = loop.right;
        SampleView v = stereoView(l, r, kRate);
        Rig<GrainEngine> rig;
        rig.params.jitter = 0.5;
        rig.params.size = 120.0;
        std::vector<GivenUp> given;
        const SampleHead head{forward ? kRate * 0.2 : kRate * 1.8, forward ? 0.5 : -0.5};
        const Take t =
            rig.play(v, head, frames(1.0), 32, false, [&](int call, std::size_t, SampleView& view, SampleHead&) {
                // Every call the edge ahead of the head moves toward it.
                spoil(given, call, l, r);
                if (call == 0)
                    return;
                if (forward) {
                    const std::size_t was = view.frames;
                    view.frames = std::max<std::size_t>(view.frames - 300, frames(0.25));
                    given.push_back({view.frames, was, call});
                } else {
                    const std::size_t was = view.first;
                    view.first = std::min<std::size_t>(view.first + 300, frames(1.75));
                    given.push_back({was, view.first, call});
                }
            });
        CHECK(allFinite(t, 4.0));
    }
    // first rising behind a forward head, past grains still sounding there.
    std::vector<float> l = loop.left, r = loop.right;
    SampleView v = stereoView(l, r, kRate);
    Rig<GrainEngine> rig;
    rig.params.size = 200.0;
    rig.params.taps = 3;
    rig.params.spacing = 0.5;
    std::vector<GivenUp> given;
    const Take t =
        rig.play(v, {0.0, 1.0}, frames(1.5), 32, false, [&](int call, std::size_t at, SampleView& view, SampleHead&) {
            spoil(given, call, l, r);
            const std::size_t was = view.first;
            view.first = std::min<std::size_t>(at > 2000 ? at - 2000 : 0, view.frames);
            given.push_back({was, view.first, call});
        });
    CHECK(allFinite(t, 4.0));
}

TEST_CASE("Moving the loop under the head never moves a read already sounding", "[dsp][sample][grain]") {
    // The loop's start moves past the head, which the caller folds into the new loop.
    const std::vector<float> x = sine(110.0, kRate, 1.0);
    for (const std::size_t when : {20000u, 25000u, 30720u, 35000u}) {
        CAPTURE(when);
        SampleView v = monoView(x, kRate);
        v.wrap = LoopWrap::loop;
        v.loopA = 9600.0;
        v.loopB = 14400.0;
        Rig<GrainEngine> rig;
        const Take t = rig.play(v, {0.0, 1.0}, frames(0.85), 32, false,
                                [&](int, std::size_t at, SampleView& view, SampleHead& head) {
                                    if (at < when || view.loopA == 12000.0)
                                        return;
                                    view.loopA = 12000.0;
                                    head.position = foldIntoLoop(loopSpan(view), head.position);
                                });
        float most = 0.0f;
        for (std::size_t i = 1; i < t.left.size(); ++i)
            most = std::max(most, std::abs(t.left[i] - t.left[i - 1]));
        CHECK(most < kCellStepBound);
    }
}

TEST_CASE("First, End and the loop moved every call, looping or ping-pong, never click", "[dsp][sample][grain]") {
    for (const int moving : {0, 1, 2})
        for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong})
            for (const double step : {1.0, -1.0, 2.0})
                for (const double semitones : {0.0, 12.0}) {
                    CAPTURE(moving, static_cast<int>(wrap), step, semitones);
                    CHECK(largestStepWhileMoving<GrainEngine>(moving, wrap, step, semitones) < kCellStepBound);
                }
}

TEST_CASE("A start between two hits sounds nothing from before it", "[dsp][sample][grain]") {
    // A loud 3 kHz tone up to the start, then quiet 200 Hz: what the take holds at 3 kHz came from before the start.
    std::vector<float> x(frames(2.0), 0.0f);
    const std::size_t start = frames(1.0);
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        x[i] = static_cast<float>(i < start ? 0.5 * std::sin(2.0 * 3.14159265358979323846 * 3000.0 * t)
                                            : 0.1 * std::sin(2.0 * 3.14159265358979323846 * 200.0 * t));
    }
    const SampleView v = monoView(x, kRate);
    for (double step : {0.0, 0.25, 1.0}) {
        for (double jitter : {0.0, 1.0}) {
            CAPTURE(step, jitter);
            Rig<GrainEngine> rig;
            rig.params.jitter = jitter;
            rig.params.size = 250.0;
            const Take t = rig.play(v, {static_cast<double>(start), step}, frames(0.5));
            const double leak = toneLevel(t.left, 0, t.left.size(), 3000.0, kRate);
            CAPTURE(toDb(leak / 0.5));
            CHECK(toDb(leak / 0.5) < -60.0);
        }
    }
}

TEST_CASE("A jump of the head crosses over without a click", "[dsp][sample][grain]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    const double smooth = roughness(sine(220.0, kRate, 0.1), 0, frames(0.1));
    for (double step : {1.0, 0.5, 0.0, -1.0}) {
        CAPTURE(step);
        Rig<GrainEngine> rig;
        const Take t = rig.play(v, {kRate * 3.0, step}, frames(0.6), 32, false,
                                [&](int call, std::size_t, SampleView&, SampleHead& head) {
                                    if (call == 400)
                                        head.position = kRate * 1.01234;
                                    if (call == 600)
                                        head.position = kRate * 4.5;
                                });
        CHECK(roughness(t.left, frames(0.05), t.left.size()) < 2.0 * smooth);
    }
}

TEST_CASE("Small moves, turns and jumps every call cost what steady playback does, without a click",
          "[dsp][sample][grain]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    const double smooth = roughness(sine(220.0, kRate, 0.1), 0, frames(0.1));
    const std::size_t n = frames(1.0);
    Rig<GrainEngine> steady;
    const double base =
        grainWork(steady, v, {kRate * 2.0, 0.5}, n, 32, [](int, std::size_t, SampleView&, SampleHead&) {});
    struct Motion {
        const char* name;
        int chunk;
        void (*each)(int, std::size_t, SampleView&, SampleHead&);
    };
    const Motion motions[] = {
        {"small moves", 32,
         [](int call, std::size_t, SampleView&, SampleHead& h) { h.position += (call % 2 == 0 ? 40.0 : -25.0); }},
        {"turns", 32, [](int call, std::size_t, SampleView&, SampleHead& h) { h.step = call % 20 < 10 ? 0.5 : -0.5; }},
        {"jumps every call", 32,
         [](int call, std::size_t, SampleView&, SampleHead& h) { h.position = kRate * (2.0 + 0.37 * (call % 5)); }},
        {"one-frame scrub", 1,
         [](int call, std::size_t, SampleView&, SampleHead& h) {
             h.position = kRate * 2.0 + 2000.0 * std::sin(call * 0.0005);
             h.step = 0.0;
         }},
    };
    for (const Motion& m : motions) {
        CAPTURE(m.name);
        Rig<GrainEngine> rig;
        Take t;
        const double work = grainWork(rig, v, {kRate * 2.0, 0.5}, n, m.chunk, m.each);
        CHECK(work <= 1.15 * base);
        Rig<GrainEngine> again;
        t = again.play(v, {kRate * 2.0, 0.5}, n, m.chunk, false, m.each);
        CAPTURE(roughness(t.left, frames(0.05), n) / smooth);
        CHECK(roughness(t.left, frames(0.05), n) < 2.0 * smooth);
    }
}

TEST_CASE("A 6 Hz vibrato on the pitch has no steps", "[dsp][sample][grain]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    for (int chunk : {32, 1}) {
        CAPTURE(chunk);
        Rig<GrainEngine> rig;
        const Take t = rig.play(
            v, {kRate * 1.0, 0.5}, frames(1.0), chunk, false, [&](int, std::size_t at, SampleView&, SampleHead&) {
                const double cents =
                    50.0 * std::sin(2.0 * 3.14159265358979323846 * 6.0 * static_cast<double>(at) / kRate);
                rig.pitch = std::exp2(cents / 1200.0);
            });
        // The periods between rising zero crossings follow the vibrato: none differs from its neighbours' mean by
        // more than the vibrato itself moves in a period.
        std::vector<double> crossings;
        for (std::size_t i = frames(0.1); i < t.left.size(); ++i)
            if (t.left[i - 1] < 0.0f && t.left[i] >= 0.0f)
                crossings.push_back(static_cast<double>(i - 1) +
                                    t.left[i - 1] / static_cast<double>(t.left[i - 1] - t.left[i]));
        REQUIRE(crossings.size() > 100);
        double worst = 0.0;
        for (std::size_t i = 2; i < crossings.size(); ++i) {
            const double a = crossings[i - 1] - crossings[i - 2], b = crossings[i] - crossings[i - 1];
            worst = std::max(worst, std::abs(b - a) / a);
        }
        // 50 cents at 6 Hz moves a period by at most 2 pi 6 (2^(50/1200) - 1) / 220 = 0.5%.
        CAPTURE(worst);
        CHECK(worst < 0.01);
        CHECK(roughness(t.left, frames(0.05), t.left.size()) <
              2.0 * roughness(sine(220.0 * std::exp2(50.0 / 1200.0), kRate, 0.1), 0, frames(0.1)));
    }
}

TEST_CASE("Granular's parameters swept every call stay finite, bounded and within the file's level, an attack within "
          "0.5 dB of it",
          "[dsp][sample][grain]") {
    const Loop loop = hitLoop(kRate);
    SampleView v = stereoView(loop.left, loop.right, kRate);
    v.loopA = kRate * 0.3;
    v.loopB = kRate * 1.3;
    v.wrap = LoopWrap::pingPong;
    const double source = std::max(peakAbs(loop.left, 0, loop.left.size()), peakAbs(loop.right, 0, loop.right.size()));
    Noise noise{99};
    for (int chunk : {32, 7, 1}) {
        CAPTURE(chunk);
        Rig<GrainEngine> rig;
        // Where each call began and whether it played any of an attack.
        std::vector<std::pair<std::size_t, bool>> calls;
        const Take t = rig.play(v, {kRate * 0.1, 1.0}, frames(1.5), chunk, false,
                                [&](int call, std::size_t at, SampleView&, SampleHead& h) {
                                    if (call > 0)
                                        calls.back().second = rig.engine->attacked();
                                    calls.emplace_back(at, false);
                                    auto& p = rig.params;
                                    p.size = 1.0 + 300.0 * (0.5 + 0.5 * noise.next());
                                    p.density = 0.5 + 11.0 * (0.5 + 0.5 * noise.next());
                                    p.jitter = 1.2 * noise.next();
                                    p.spread = 1.2 * noise.next();
                                    p.smooth = 1.2 * noise.next();
                                    p.spacing = 1.2 * noise.next();
                                    p.taps = static_cast<int>(10.0 * noise.next());
                                    p.taper = static_cast<GrainTaper>(call % 6);
                                    if (call % 97 == 0)
                                        p.size = std::numeric_limits<double>::quiet_NaN();
                                    if (call % 89 == 0)
                                        p.density = std::numeric_limits<double>::infinity();
                                    rig.pitch = std::exp2(3.0 * noise.next());
                                    h.step = 4.0 * noise.next();
                                    if (call % 50 == 0)
                                        h.position = kRate * (1.0 + noise.next());
                                });
        calls.back().second = rig.engine->attacked();
        CHECK(allFinite(t, 4.0));
        double grains = 0.0, attacks = 0.0;
        for (std::size_t i = 0; i < calls.size(); ++i) {
            const std::size_t to = i + 1 < calls.size() ? calls[i + 1].first : t.left.size();
            double& most = calls[i].second ? attacks : grains;
            most = std::max({most, peakAbs(t.left, calls[i].first, to), peakAbs(t.right, calls[i].first, to)});
        }
        CAPTURE(grains / source, attacks / source);
        CHECK(grains <= source);
        CHECK(toDb(attacks / source) < 0.5);
    }
}

TEST_CASE("A loop plays through its seam without a click, and a short one reads only itself", "[dsp][sample][grain]") {
    // A loop of whole periods: through the seam the tone goes on unbroken.
    const auto tone = sine(200.0, kRate, 3.0);
    SampleView v = monoView(tone, kRate);
    v.loopA = kRate * 0.5;
    v.loopB = kRate * 0.5 + 240.0 * 50.0; // 50 periods: 0.25 s
    v.wrap = LoopWrap::loop;
    const double smooth = roughness(sine(200.0, kRate, 0.1), 0, frames(0.1));
    for (double step : {1.0, 0.6, 1.7}) {
        CAPTURE(step);
        Rig<GrainEngine> rig;
        const Take t = rig.play(v, {kRate * 0.6, step}, frames(1.5));
        CHECK(roughness(t.left, frames(0.05), t.left.size()) < 2.0 * smooth);
        CHECK(std::abs(toDb(toneLevel(t.left, frames(0.05), t.left.size(), 200.0, kRate) / 0.5)) < 0.5);
    }
    // A loop shorter than a grain, with nothing readable outside it.
    std::vector<float> spoiled = tone;
    const auto a = static_cast<std::size_t>(kRate * 0.5), b = a + 240 * 3;
    for (std::size_t i = 0; i < spoiled.size(); ++i)
        if (i < a || i >= b)
            spoiled[i] = std::numeric_limits<float>::quiet_NaN();
    SampleView s = monoView(spoiled, kRate);
    s.loopA = static_cast<double>(a);
    s.loopB = static_cast<double>(b);
    for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong}) {
        s.wrap = wrap;
        for (double step : {1.0, -1.0, 0.3}) {
            CAPTURE(static_cast<int>(wrap), step);
            Rig<GrainEngine> rig;
            rig.params.size = 100.0;
            rig.params.jitter = 0.5;
            const Take t = rig.play(s, {static_cast<double>(a) + 100.0, step}, frames(0.5));
            CHECK(allFinite(t, 4.0));
            CHECK(rms(t.left.data(), frames(0.1), t.left.size()) > 0.1);
        }
    }
}

TEST_CASE("A looping head's grains read where it is, and its hits play alike, lap after lap", "[dsp][sample][grain]") {
    // A pad as Kindred plays it: the whole file looped, at speed .67 and up 3.3 semitones, for more than two laps.
    const Loop loop = hitLoop(kRate);
    SampleView v = stereoView(loop.left, loop.right, kRate);
    v.loopA = 0.0;
    v.loopB = static_cast<double>(v.frames);
    v.wrap = LoopWrap::loop;
    const double length = v.loopB - v.loopA;
    constexpr double kStep = 0.67, kStart = 0.1 * kRate;
    Rig<GrainEngine> rig;
    rig.pitch = std::pow(2.0, 3.3 / 12.0);
    const auto lap = static_cast<std::size_t>(length / kStep);
    double farthest = 0.0;
    GrainEngine::Report report;
    const Take t = rig.play(v, {kStart, kStep}, 3 * lap + frames(0.1), 32, false,
                            [&](int, std::size_t, SampleView& view, SampleHead& head) {
                                rig.engine->report(report);
                                for (int i = 0; i < report.count; ++i) {
                                    const auto& g = report.grains[static_cast<std::size_t>(i)];
                                    if (g.level < 0.05f)
                                        continue;
                                    const double d = std::abs(static_cast<double>(g.position) - head.position);
                                    farthest = std::max(farthest, std::min(d, length - d));
                                }
                                (void)view;
                            });
    // A grain reads at most a grain's drift, the search and the jitter from the head, and an attack's grain what the
    // attack has read past it.
    CHECK(farthest < 0.06 * kRate);
    // Each hit on every lap: its attack is the file read from where the head crosses the onset found, and where the
    // file is quiet before it nothing of it sounds before.
    SampleReader reader;
    reader.prepare();
    OnsetFinder finder;
    finder.prepare();
    const double rho = rig.pitch;
    int hits = 0;
    for (const std::size_t hit : loop.onsets) {
        const double onset =
            finder.next(v, static_cast<double>(hit) - 0.002 * kRate, static_cast<double>(hit) + 0.002 * kRate);
        REQUIRE(onset != OnsetFinder::kNone);
        for (int l = 0; l < 3; ++l) {
            const double crossed = (onset + l * length - kStart) / kStep;
            if (crossed < static_cast<double>(frames(0.02)) ||
                crossed + static_cast<double>(frames(0.012)) > static_cast<double>(t.left.size()))
                continue;
            CAPTURE(onset, l);
            const auto from = static_cast<std::size_t>(std::ceil(crossed)) + 1;
            const auto to = from + frames(0.012);
            double error = 0.0, power = 0.0;
            for (std::size_t i = from; i < to; ++i) {
                float left = 0.0f, right = 0.0f;
                reader.read(v, onset + rho * (static_cast<double>(i) - crossed), rho, loopSpan(v), left, right,
                            SampleReader::kKeepHz / rho);
                error += (t.left[i] - left) * (t.left[i] - left);
                power += static_cast<double>(left) * left;
            }
            CHECK(10.0 * std::log10(error / power) < -60.0);
            const double before = peakAbs(loop.left, hit - frames(0.008), hit - frames(0.001));
            const double peak = peakAbs(t.left, from, to);
            if (toDb(before / peak) < -60.0) {
                const auto at = static_cast<std::size_t>(crossed);
                CHECK(toDb(peakAbs(t.left, at - frames(0.008), at - frames(0.001)) / peak) < -40.0);
            }
            ++hits;
        }
    }
    CHECK(hits == 23);
}

TEST_CASE("The report holds the grains sounding, the loudest where more sound", "[dsp][sample][grain]") {
    // At a low rate, where a voice's budget leaves room for more grains than the report holds (grain_law.h).
    constexpr double rate = 8000.0;
    const auto tone = sine(220.0, rate, 6.0);
    const SampleView v = monoView(tone, rate);
    Rig<GrainEngine> rig(rate);
    rig.params.density = 10.0;
    rig.params.taps = 8;
    rig.params.spacing = 0.2;
    rig.params.size = 250.0;
    GrainEngine::Report report;
    int most = 0;
    rig.play(v, {rate * 3.0, 1.0}, frames(0.5, rate), 32, false, [&](int, std::size_t, SampleView&, SampleHead&) {
        rig.engine->report(report);
        const int sounding = rig.engine->sounding();
        most = std::max(most, sounding);
        CHECK(report.count == std::min(sounding, static_cast<int>(report.grains.size())));
        for (int i = 0; i < report.count; ++i) {
            const auto& m = report.grains[static_cast<std::size_t>(i)];
            CHECK(m.position >= 0.0f);
            CHECK(m.position <= static_cast<float>(v.frames));
            CHECK(m.level >= 0.0f);
            CHECK(m.level <= 1.0f);
            CHECK(m.tap < kGrainMaxTaps);
        }
    });
    CHECK(most > static_cast<int>(report.grains.size()));
}

TEST_CASE("Each grain reported is where its window says: its age and taper give its level", "[dsp][sample][grain]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    const GrainWindows& windows = GrainWindows::shared();
    for (const GrainTaper taper : kTapers) {
        CAPTURE(static_cast<int>(taper));
        Rig<GrainEngine> rig;
        rig.params.density = 4.0;
        rig.params.taps = 3;
        rig.params.spacing = 0.1;
        rig.params.size = 80.0;
        rig.params.taper = taper;
        GrainEngine::Report report;
        int marks = 0;
        float lowest = 1.0f, highest = 0.0f, youngest = 1.0f, oldest = 0.0f;
        rig.play(v, {kRate * 2.0, 0.8}, frames(0.5), 32, false, [&](int call, std::size_t, SampleView&, SampleHead&) {
            if (call == 0)
                return;
            rig.engine->report(report);
            for (int i = 0; i < report.count; ++i) {
                const auto& m = report.grains[static_cast<std::size_t>(i)];
                CHECK(m.taper == taper);
                CHECK(m.age >= 0.0f);
                CHECK(m.age <= 1.0f);
                CHECK(m.level == Approx(windows.at(taper, m.age)).margin(1.0e-5));
                lowest = std::min(lowest, m.level);
                highest = std::max(highest, m.level);
                youngest = std::min(youngest, m.age);
                oldest = std::max(oldest, m.age);
                ++marks;
            }
        });
        CHECK(marks > 1000);
        CHECK(youngest < 0.05f);
        CHECK(oldest > 0.95f);
        CHECK(lowest < 0.2f);
        CHECK(highest > 0.95f);
    }
}

TEST_CASE("A grain cut short reports the fade it sounds, under its window", "[dsp][sample][grain]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    const GrainWindows& windows = GrainWindows::shared();
    Rig<GrainEngine> rig;
    rig.params.density = 4.0;
    rig.params.size = 200.0;
    GrainEngine::Report report;
    bool below = false;
    // The head jumps a second on: the grains sounding fade out over a crossing while those where it lands fade in.
    rig.play(v, {kRate * 2.0, 1.0}, frames(0.3), 32, false, [&](int call, std::size_t, SampleView&, SampleHead& h) {
        if (call == 200)
            h.position += kRate;
        if (call != 201)
            return;
        rig.engine->report(report);
        for (int i = 0; i < report.count; ++i) {
            const auto& m = report.grains[static_cast<std::size_t>(i)];
            CHECK(m.level <= windows.at(m.taper, m.age) + 1.0e-5f);
            below = below || m.level < windows.at(m.taper, m.age) - 0.01f;
        }
    });
    CHECK(below);
}

namespace {

std::vector<float> noise(std::size_t n, std::uint32_t seed) {
    Noise source{seed};
    std::vector<float> x(n);
    for (auto& v : x)
        v = static_cast<float>(0.3 * source.next());
    return x;
}

// Two seconds of stereo noise at 48 kHz with octave levels on both sides, as a sampler cell gives a player's sound:
// the costliest file a grain reads.
struct Clip {
    std::vector<float> left = noise(frames(2.0), 3), right = noise(frames(2.0), 4);
    Octaves leftLevels = octaves(left, 7), rightLevels = octaves(right, 7);

    // Looping all of it, or 40 ms at the end of its first second: where a read near a bound takes finer levels.
    SampleView view(bool nearEnd) const {
        SampleView v = stereoView(left, right, kRate);
        leftLevels.attach(v);
        for (std::size_t k = 0; k < rightLevels.level.size(); ++k)
            v.level[k][1] = rightLevels.level[k].data();
        v.wrap = LoopWrap::loop;
        v.loopA = 0.0;
        v.loopB = static_cast<double>(v.frames);
        if (nearEnd) {
            v.frames = frames(1.0);
            v.loopA = 0.96 * kRate;
            v.loopB = kRate;
        }
        return v;
    }
};

// A voice's cost over a take, in frames weighed a sample (GrainEngine::weighed): its mean, and its costliest 512
// samples, as a host's block takes them. `each` may move the pitch and the params before every call of 32.
struct Cost {
    double mean = 0.0, block = 0.0;
};

template <class Each>
Cost cost(GrainEngine& engine, GrainEngine::Params params, const SampleView& v, double rate, double seconds,
          Each each) {
    SampleHead head{v.loopA, 0.67 * v.rate / rate};
    engine.start(v, head, rate, 1);
    std::array<float, 32> left{}, right{};
    const LoopSpan loop = loopSpan(v);
    double pitch = 1.0, all = 0.0, block = 0.0;
    Cost c;
    const auto n = frames(seconds, rate) / 512 * 512;
    for (std::size_t at = 0; at < n; at += 32) {
        each(at, pitch, params);
        engine.render(v, head, rate, pitch, params, left.data(), right.data(), 32);
        head.position += head.step * 32;
        if (inLoop(loop, head.position - head.step * 32))
            head.position = foldIntoLoop(loop, head.position);
        all += engine.weighed() * 32;
        block += engine.weighed() * 32;
        if ((at + 32) % 512 == 0) {
            c.block = std::max(c.block, block / 512);
            block = 0.0;
        }
    }
    c.mean = all / static_cast<double>(n);
    return c;
}

// How far past its budget a voice's costliest 512 samples may go: where its grains' reads cost more than the
// grains already sounding were laid for (the start, a read nearing a bound), and while a modulation sweeps.
constexpr double kBlockOver = 1.55;
// Nine voices near End at +36 semitones: the default settings' median share of a 48 kHz block on the M4 Max the budget
// was set on, and how many times that the costliest settings may cost on any machine. There they cost 3.7 times it at
// 48 kHz and 4.3 at 192 kHz, and 68 times with the budget lifted.
constexpr double kDefaultShareFitted = .102;
constexpr double kCostliestOverDefault = 6.0;
constexpr double kSweepOver = 1.75;

GrainEngine::Params costliest(double size) {
    GrainEngine::Params p;
    p.density = kGrainDensityMax;
    p.taps = kGrainMaxTaps;
    p.size = size;
    return p;
}

// Whether a wall clock means anything in this build: optimised, its assertions off, and no sanitizer slowing it.
constexpr bool timedBuild() {
#if !defined(NDEBUG) || defined(__SANITIZE_ADDRESS__)
    return false;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || __has_feature(memory_sanitizer)
    return false;
#else
    return true;
#endif
#else
    return true;
#endif
}

} // namespace

TEST_CASE("No grain reads a frame a move gave up once its crossing is over, while First, End and a loop between "
          "frames move",
          "[dsp][sample][grain]") {
    const std::vector<float> x = sine(110.0, kRate, 3.0);
    GrainEngine::Params p;
    p.size = 200.0;
    p.taps = 3;
    p.spacing = 0.2;
    for (const LoopWrap wrap : {LoopWrap::none, LoopWrap::loop, LoopWrap::pingPong})
        for (const double step : {0.67, -0.67})
            for (const double semitones : {0.0, 19.0}) {
                CAPTURE(wrap, step, semitones);
                int spoiled = 0;
                float loudest = 0.0f;
                CHECK(nonFiniteWhileMoving<GrainEngine>(
                          x, p, wrap, step, semitones, [](const SampleView& v) { return v; }, spoiled, loudest) == 0);
                CHECK(spoiled > 10);
                CHECK(loudest > 0.1f);
            }
}

TEST_CASE("A voice's grains cost no more than its budget at the costliest settings", "[dsp][sample][grain]") {
    const Clip clip;
    auto engine = std::make_unique<GrainEngine>();
    engine->prepare(192000.0);
    for (const double rate : {44100.0, 48000.0, 192000.0})
        for (const double size : hba::core::test::sweep({2.0, 10.0, 40.0, 250.0}))
            for (const double semitones : {0.0, 19.0, 36.0})
                for (const bool nearEnd : {false, true}) {
                    CAPTURE(rate, size, semitones, nearEnd);
                    const double allowance = grainWorkAllowance(rate);
                    const Cost c = cost(
                        *engine, costliest(size), clip.view(nearEnd), rate, 0.5,
                        [&](std::size_t, double& pitch, GrainEngine::Params&) { pitch = std::exp2(semitones / 12.0); });
                    CHECK(c.mean <= 1.02 * allowance);
                    CHECK(c.block <= kBlockOver * allowance);
                }
}

TEST_CASE("A voice's grains keep to their budget while a modulation sweeps the pitch or Size", "[dsp][sample][grain]") {
    const Clip clip;
    auto engine = std::make_unique<GrainEngine>();
    engine->prepare(192000.0);
    // A triangle each half second: from 0 to +36 semitones and back, or from 250 ms to 2 ms and back.
    const auto triangle = [](std::size_t at, double rate) {
        const double phase = std::fmod(static_cast<double>(at) / rate, 0.5) / 0.5;
        return phase < 0.5 ? 2.0 * phase : 2.0 - 2.0 * phase;
    };
    for (const double rate : {48000.0, 192000.0})
        for (const bool nearEnd : {false, true}) {
            CAPTURE(rate, nearEnd);
            const double allowance = grainWorkAllowance(rate);
            const Cost pitched = cost(*engine, costliest(250.0), clip.view(nearEnd), rate, 1.5,
                                      [&](std::size_t at, double& pitch, GrainEngine::Params&) {
                                          pitch = std::exp2(36.0 * triangle(at, rate) / 12.0);
                                      });
            CHECK(pitched.mean <= 1.02 * allowance);
            CHECK(pitched.block <= kSweepOver * allowance);
            const Cost sized = cost(*engine, costliest(250.0), clip.view(nearEnd), rate, 1.5,
                                    [&](std::size_t at, double&, GrainEngine::Params& p) {
                                        p.size = 250.0 * std::pow(2.0 / 250.0, triangle(at, rate));
                                    });
            CHECK(sized.mean <= 1.02 * allowance);
            CHECK(sized.block <= kSweepOver * allowance);
        }
}

TEST_CASE("A voice's taps keep to their budget at small Spacing, where their copies of a hit and of the start read",
          "[dsp][sample][grain]") {
    // Taps 8 at the most Density from the start of a loop: eight starts and copies of every hit from a few samples to
    // a few hundred milliseconds apart. Those that read the same frames share their reads; starts that read frames no
    // other copy reads give way past kGrainAttackShare.
    constexpr double kAttackOver = 1.35;
    const Clip clip;
    auto engine = std::make_unique<GrainEngine>();
    engine->prepare(192000.0);
    for (const double rate : {44100.0, 48000.0, 192000.0})
        for (const double spacing : hba::core::test::sweep({0.0005, 0.005, 0.02, 0.05, 0.2}))
            for (const double size : {2.0, 250.0})
                for (const double semitones : {0.0, 19.0})
                    for (const bool nearEnd : {false, true}) {
                        CAPTURE(rate, spacing, size, semitones, nearEnd);
                        GrainEngine::Params p = costliest(size);
                        p.spacing = spacing;
                        const Cost c = cost(*engine, p, clip.view(nearEnd), rate, 0.5,
                                            [&](std::size_t, double& pitch, GrainEngine::Params&) {
                                                pitch = std::exp2(semitones / 12.0);
                                            });
                        CAPTURE(c.block / grainWorkAllowance(rate));
                        CHECK(c.block <= kAttackOver * grainWorkAllowance(rate));
                    }
}

TEST_CASE("Ordinary settings thin only at Density 4 and Taps 3 pitched up, at 44.1 and 48 kHz",
          "[dsp][sample][grain]") {
    // Density 2 to 4, Taps 1 to 3, Size from 10 ms, within an octave of the file's pitch, on a stereo file: they fit
    // the budget and play as they did before there was one, but for Density 4 with Taps 3 pitched up (its reads
    // reach further), whose third tap thins, and Density 3 with Taps 3 at Size 10 an octave up. The first two taps
    // never thin.
    const Clip clip;
    auto engine = std::make_unique<GrainEngine>();
    engine->prepare(192000.0);
    for (const double rate : {44100.0, 48000.0})
        for (const double density : {2.0, 3.0, 4.0})
            for (const int taps : {1, 2, 3})
                for (const double size : hba::core::test::sweep({40.0, 10.0, 250.0}))
                    for (const double semitones : {-12.0, 0.0, 7.0, 10.0}) {
                        CAPTURE(rate, density, taps, size, semitones);
                        GrainEngine::Params p;
                        p.density = density;
                        p.taps = taps;
                        p.size = size;
                        std::array<bool, kGrainMaxTaps> thinned{};
                        GrainEngine::Report report;
                        cost(*engine, p, clip.view(false), rate, 0.5,
                             [&](std::size_t at, double& pitch, GrainEngine::Params&) {
                                 pitch = std::exp2(semitones / 12.0);
                                 if (at == 0)
                                     return;
                                 engine->report(report);
                                 for (std::size_t k = 0; k < static_cast<std::size_t>(taps); ++k)
                                     thinned[k] = thinned[k] || report.density[k] != static_cast<float>(density);
                             });
                        CHECK_FALSE(thinned[0]);
                        CHECK_FALSE(thinned[1]);
                        if (density < 4.0 && semitones < 10.0)
                            CHECK_FALSE(thinned[2]);
                        if (density < 4.0 && size > 10.0)
                            CHECK_FALSE(thinned[2]);
                    }
}

TEST_CASE("A voice thinned or shed before plays from its start as a new one does", "[dsp][sample][grain]") {
    const Clip clip;
    const auto take = [&](GrainEngine& engine, double rate) {
        const SampleView v = clip.view(false);
        SampleHead head{v.loopA, 0.67 * v.rate / rate};
        engine.start(v, head, rate, 7);
        std::vector<float> out;
        std::array<float, 32> left{}, right{};
        for (int call = 0; call < 300; ++call) {
            engine.render(v, head, rate, std::exp2(10.0 / 12.0), costliest(250.0), left.data(), right.data(), 32);
            head.position += head.step * 32;
            out.insert(out.end(), left.begin(), left.end());
            out.insert(out.end(), right.begin(), right.end());
        }
        return out;
    };
    auto fresh = std::make_unique<GrainEngine>();
    fresh->prepare(192000.0);
    auto used = std::make_unique<GrainEngine>();
    used->prepare(192000.0);
    cost(*used, costliest(2.0), clip.view(true), 192000.0, 0.2,
         [](std::size_t, double& pitch, GrainEngine::Params&) { pitch = 8.0; });
    for (const double rate : {48000.0, 192000.0}) {
        CAPTURE(rate);
        CHECK(take(*used, rate) == take(*fresh, rate));
        // Again, after the same take: a tap thinned part way keeps nothing of where its last grain fell.
        CHECK(take(*used, rate) == take(*fresh, rate));
    }
}

TEST_CASE("With the budget lifted a voice lays every grain at every rate, and plays as a live one does where it fits",
          "[dsp][sample][grain]") {
    const Clip clip;
    struct Take {
        std::vector<float> out;
        double sounding = 0.0; // grains sounding, over the take's calls
        double share = 1.0;    // the least of its grains any tap laid on any call (grainTapShare)
        bool pastTaps = true;  // every tap past Taps reported at Density 0
    };
    const auto take = [&](GrainEngine::Params p, bool budget, double rate, double semitones, bool nearEnd) {
        p.budget = budget;
        auto engine = std::make_unique<GrainEngine>();
        engine->prepare(192000.0);
        const SampleView v = clip.view(nearEnd);
        const LoopSpan loop = loopSpan(v);
        SampleHead head{v.loopA, 0.67 * v.rate / rate};
        engine->start(v, head, rate, 5);
        Take t;
        std::array<float, 32> left{}, right{};
        GrainEngine::Report report;
        const auto calls = frames(0.2, rate) / 32;
        for (std::size_t call = 0; call < calls; ++call) {
            engine->render(v, head, rate, std::exp2(semitones / 12.0), p, left.data(), right.data(), 32);
            head.position += head.step * 32;
            if (inLoop(loop, head.position - head.step * 32))
                head.position = foldIntoLoop(loop, head.position);
            t.out.insert(t.out.end(), left.begin(), left.end());
            t.out.insert(t.out.end(), right.begin(), right.end());
            t.sounding += engine->sounding();
            engine->report(report);
            for (std::size_t k = 0; k < static_cast<std::size_t>(kGrainMaxTaps); ++k) {
                if (k < static_cast<std::size_t>(p.taps))
                    t.share = std::min(t.share, grainTapShare(report.density[k], p.density));
                else
                    t.pastTaps = t.pastTaps && report.density[k] == 0.0f;
            }
        }
        t.sounding /= static_cast<double>(calls);
        return t;
    };
    SECTION("where the budget fits, lifting it changes nothing") {
        for (const auto& [density, taps, size, semitones] :
             {std::tuple{2.0, 1, 40.0, 0.0}, std::tuple{3.0, 2, 40.0, 7.0}, std::tuple{4.0, 3, 40.0, 0.0},
              std::tuple{4.0, 3, 250.0, -12.0}, std::tuple{2.0, 2, 10.0, 12.0}}) {
            CAPTURE(density, taps, size, semitones);
            GrainEngine::Params p;
            p.density = density;
            p.taps = taps;
            p.size = size;
            const Take live = take(p, true, 48000.0, semitones, false);
            const Take lifted = take(p, false, 48000.0, semitones, false);
            CHECK(live.share == 1.0);
            CHECK(lifted.share == 1.0);
            CHECK(live.pastTaps);
            CHECK(lifted.out == live.out);
        }
    }
    SECTION("where it binds, the live voice thins and the lifted one lays every grain, at 48 and 192 kHz") {
        for (const double rate : {48000.0, 192000.0})
            for (const auto& [size, semitones, nearEnd] :
                 {std::tuple{2.0, 36.0, true}, std::tuple{250.0, 19.0, false}}) {
                CAPTURE(rate, size, semitones, nearEnd);
                const Take live = take(costliest(size), true, rate, semitones, nearEnd);
                const Take lifted = take(costliest(size), false, rate, semitones, nearEnd);
                CHECK(live.share < 0.5);
                CHECK(lifted.share == 1.0);
                // Each tap's grains overlap Density deep: eight taps of ten.
                CHECK(lifted.sounding >= 0.9 * kGrainMaxTaps * kGrainDensityMax);
                CHECK(live.sounding < 0.5 * lifted.sounding);
            }
    }
    SECTION("a picture reads each tap's share of its grains") {
        CHECK(grainTapShare(10.0f, 10.0) == 1.0);
        CHECK(grainTapShare(2.5f, 10.0) == 0.25);
        CHECK(grainTapShare(0.0f, 10.0) == 0.0);
        CHECK(grainTapShare(4.0f, 0.0) == 0.0);
        CHECK(grainTapShare(std::numeric_limits<double>::quiet_NaN(), 4.0) == 0.0);
        CHECK(grainTapShare(0.0f, 10.0, true) == 1.0);
    }
}

TEST_CASE("The report tells a tap that has not started from one thinned to nothing", "[dsp][sample][grain]") {
    constexpr double rate = 48000.0;
    std::vector<float> x(static_cast<std::size_t>(3.0 * rate));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(0.5 * std::sin(0.031 * static_cast<double>(i)));
    GrainEngine::Params p;
    p.taps = 3;
    p.spacing = 1.0; // each tap a quarter of a second behind the one before
    for (const double step : {1.0, -1.0})
        for (const bool looped : {false, true}) {
            CAPTURE(step, looped);
            SampleView v = monoView(x, rate);
            if (looped) {
                v.loopA = 0.5 * rate;
                v.loopB = 2.5 * rate;
                v.wrap = LoopWrap::loop;
            }
            auto engine = std::make_unique<GrainEngine>();
            engine->prepare(rate);
            SampleHead head{1.5 * rate, step};
            engine->start(v, head, rate, 3);
            std::array<float, 32> left{}, right{};
            GrainEngine::Report report;
            // After `seconds`: which taps wait, and each tap's share.
            const auto at = [&](double seconds, std::array<bool, kGrainMaxTaps>& waiting,
                                std::array<double, kGrainMaxTaps>& share) {
                const std::size_t until = frames(seconds, rate);
                while (static_cast<std::size_t>((head.position - 1.5 * rate) * step) + 32 <= until) {
                    engine->render(v, head, rate, 1.0, p, left.data(), right.data(), 32);
                    head.position += head.step * 32;
                }
                engine->report(report);
                for (std::size_t k = 0; k < static_cast<std::size_t>(kGrainMaxTaps); ++k) {
                    waiting[k] = report.waiting[k];
                    share[k] = grainTapShare(report.density[k], p.density, report.waiting[k]);
                }
            };
            std::array<bool, kGrainMaxTaps> waiting{};
            std::array<double, kGrainMaxTaps> share{};
            at(0.1, waiting, share);
            CHECK_FALSE(waiting[0]);
            CHECK(waiting[1] == !looped);
            CHECK(waiting[2] == !looped);
            CHECK(report.density[1] == (looped ? static_cast<float>(p.density) : 0.0f));
            for (std::size_t k = 0; k < 3; ++k)
                CHECK(share[k] == 1.0);
            for (std::size_t k = 3; k < static_cast<std::size_t>(kGrainMaxTaps); ++k) {
                CHECK_FALSE(waiting[k]);
                CHECK(share[k] == 0.0);
            }
            at(0.35, waiting, share);
            CHECK_FALSE(waiting[1]);
            CHECK(report.density[1] == static_cast<float>(p.density));
            CHECK(waiting[2] == !looped);
            at(0.6, waiting, share);
            for (std::size_t k = 0; k < 3; ++k) {
                CHECK_FALSE(waiting[k]);
                CHECK(share[k] == 1.0);
            }
        }
}

TEST_CASE("Nine voices at the costliest settings, in blocks of 512", "[benchmark]") {
    if (!timedBuild() || hba::core::test::sweepsSampled())
        SKIP("a wall clock is timed only in an optimised build without sanitizers, at full depth");
    const Clip clip;
    // Shares of a 512-sample block at the median, the 99th percentile and the worst for nine voices looping near End
    // at +36 semitones: each block's least time over three takes of the same blocks, the engine's cost without the
    // machine's interruptions.
    struct Shares {
        double median = 0, high = 0, worst = 0;
    };
    const auto nine = [&](double rate, const GrainEngine::Params& p) {
        constexpr int voices = 9, blocks = 300;
        const SampleView v = clip.view(true);
        std::vector<double> least(blocks, std::numeric_limits<double>::infinity());
        for (int take = 0; take < 3; ++take) {
            std::vector<std::unique_ptr<GrainEngine>> e;
            std::vector<SampleHead> h(voices, SampleHead{v.loopA, 0.67 * v.rate / rate});
            for (int k = 0; k < voices; ++k) {
                e.push_back(std::make_unique<GrainEngine>());
                e.back()->prepare(192000.0);
                e.back()->start(v, h[static_cast<std::size_t>(k)], rate, static_cast<std::uint32_t>(k + 1));
            }
            std::array<float, 512> left{}, right{};
            const LoopSpan loop = loopSpan(v);
            for (int b = 0; b < blocks; ++b) {
                const auto t0 = std::chrono::steady_clock::now();
                for (int k = 0; k < voices; ++k) {
                    SampleHead& head = h[static_cast<std::size_t>(k)];
                    e[static_cast<std::size_t>(k)]->render(v, head, rate, std::exp2(3.0), p, left.data(), right.data(),
                                                           512);
                    head.position += head.step * 512;
                    if (inLoop(loop, head.position - head.step * 512))
                        head.position = foldIntoLoop(loop, head.position);
                }
                const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                least[static_cast<std::size_t>(b)] = std::min(least[static_cast<std::size_t>(b)], t);
            }
        }
        std::ranges::sort(least);
        const double block = 512.0 / rate;
        return Shares{least[blocks / 2] / block, least[blocks * 99 / 100] / block, least.back() / block};
    };
    std::array<Shares, 2> plain, most;
    const std::array rates{48000.0, 192000.0};
    for (std::size_t k = 0; k < rates.size(); ++k) {
        plain[k] = nine(rates[k], GrainEngine::Params{});
        most[k] = nine(rates[k], costliest(kGrainSizeMinMs));
        std::printf("[benchmark] nine Granular voices near End at +36 semitones, %.0f Hz: default settings median "
                    "%.1f%%; Density 10, Taps 8, Size 2 ms median %.1f%%, 99th percentile %.1f%%, worst %.1f%% of a "
                    "512 block\n",
                    rates[k], 100 * plain[k].median, 100 * most[k].median, 100 * most[k].high, 100 * most[k].worst);
        // A voice whose grains would cost more lays fewer from its quietest taps, so on any machine the costliest
        // settings cost a bounded multiple of the default ones.
        CHECK(most[k].median < kCostliestOverDefault * plain[k].median);
    }
    // A block overrun is what a player hears. On the M4 Max the budget was set on (grain_law.h), and a machine within a
    // quarter of its speed, the 99th percentile is under half a block at 48 kHz and the worst block under one at
    // 192 kHz. A slower machine's shares are its own speed's, which the ratio above holds to the budget.
    const double measured = plain[0].median / kDefaultShareFitted;
    CAPTURE(measured);
    if (measured < 1.25) {
        CHECK(most[0].high < .5 * std::max(1.0, measured));
        CHECK(most[1].worst < std::max(1.0, measured));
    }
}
