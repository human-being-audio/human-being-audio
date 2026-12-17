// SPDX-License-Identifier: GPL-3.0-or-later
// Spectral (hba/dsp/spectral_engine.h) and its laws (hba/dsp/spectral_law.h): at its defaults it plays the file as it
// is, a hit keeps its onset, attack and level with nothing before it, the pitch holds at every speed, the effects
// follow their laws, a head that stays holds what is where it is, and the caller's contract (calls of any size, a live
// view, moving bounds and loops, -0, mono, any rate) holds.
#include "SampleEngineRig.h"
#include "SampleHits.h"
#include "SampleMoves.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/core/sample_engine_params.h>
#include <hba/dsp/sample_onsets.h>
#include <hba/dsp/sample_reader.h>
#include <hba/dsp/spectral_engine.h>
#include <hba/dsp/spectral_law.h>
#include <hba/dsp/stft.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

using Catch::Approx;
using namespace hba::dsp;
using namespace hba::dsp::test;

namespace {

constexpr double kRate = 48000.0;
constexpr double kTau = 2.0 * 3.14159265358979323846;

std::size_t frames(double seconds, double rate = kRate) { return static_cast<std::size_t>(seconds * rate); }

// The largest second difference in y[from, to): a step or a kink stands out of a smooth signal's.
double roughness(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double worst = 0.0;
    for (std::size_t i = std::max<std::size_t>(from, 2); i < to && i < y.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(y[i]) - 2.0 * static_cast<double>(y[i - 1]) +
                                         static_cast<double>(y[i - 2])));
    return worst;
}

double largestStep(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double worst = 0.0;
    for (std::size_t i = std::max<std::size_t>(from, 1); i < to && i < y.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(y[i]) - static_cast<double>(y[i - 1])));
    return worst;
}

// The first sample at or above `fraction` of y's peak.
std::size_t firstAbove(const std::vector<float>& y, double fraction) {
    const double p = peakAbs(y, 0, y.size());
    for (std::size_t i = 0; i < y.size(); ++i)
        if (std::abs(y[i]) >= fraction * p)
            return i;
    return y.size();
}

// White noise at 0.3.
std::vector<float> noise(double seconds, std::uint32_t seed, double lowpassHz = 0.0) {
    std::vector<float> x(frames(seconds));
    Noise n{seed};
    const double a = lowpassHz > 0.0 ? std::exp(-kTau * lowpassHz / kRate) : 0.0;
    double z = 0.0;
    for (auto& v : x) {
        const double w = 0.3 * n.next();
        z = lowpassHz > 0.0 ? (1.0 - a) * w + a * z : w;
        v = static_cast<float>(lowpassHz > 0.0 ? 4.0 * z : z);
    }
    return x;
}

// The mean power of y's bins between lo and hi Hz (Hann frames of 4096 every 2048, from `from` to `to`).
double bandPower(const std::vector<float>& y, std::size_t from, std::size_t to, double lo, double hi) {
    constexpr int n = 4096;
    RealFft<n> fft;
    fft.prepare(n);
    std::vector<float> re(n), im(n);
    const auto first = static_cast<int>(std::ceil(lo * n / kRate));
    const int last = std::max(first, static_cast<int>(std::floor(hi * n / kRate)));
    double sum = 0.0;
    int count = 0;
    for (std::size_t s = from; s + n <= to; s += n / 2) {
        for (int j = 0; j < n; ++j) {
            re[static_cast<std::size_t>(j)] =
                static_cast<float>(y[s + static_cast<std::size_t>(j)] * (0.5 - 0.5 * std::cos(kTau * j / n)));
            im[static_cast<std::size_t>(j)] = 0.0f;
        }
        fft.transformComplex(re.data(), im.data(), false);
        for (int k = first; k <= last; ++k) {
            const auto i = static_cast<std::size_t>(k);
            sum += static_cast<double>(re[i]) * re[i] + static_cast<double>(im[i]) * im[i];
            ++count;
        }
    }
    return count > 0 ? sum / count : 0.0;
}

Take play(const SampleView& v, SampleHead head, std::size_t n, const SpectralEngine::Params& p = {}, double pitch = 1.0,
          int chunk = 32) {
    Rig<SpectralEngine> rig;
    rig.params = p;
    rig.pitch = pitch;
    return rig.play(v, head, n, chunk);
}

} // namespace

TEST_CASE("Spectral clamps to the rows every product offers", "[dsp][sample][spectral]") {
    using hba::core::SampleField;
    using hba::core::sampleRange;
    for (SampleField f : {SampleField::fill, SampleField::blur, SampleField::sift, SampleField::comb}) {
        CHECK(sampleRange(f).min == 0.0f);
        CHECK(sampleRange(f).max == 1.0f);
    }
    CHECK(static_cast<double>(sampleRange(SampleField::low).min) == kSpectralLowestHz);
    CHECK(static_cast<double>(sampleRange(SampleField::low).max) == kSpectralHighestHz);
    CHECK(static_cast<double>(sampleRange(SampleField::high).min) == kSpectralLowestHz);
    CHECK(static_cast<double>(sampleRange(SampleField::high).max) == kSpectralHighestHz);
    CHECK(static_cast<double>(sampleRange(SampleField::formant).min) == -kSpectralFormantSemitones);
    CHECK(static_cast<double>(sampleRange(SampleField::formant).max) == kSpectralFormantSemitones);
    const SpectralEngine::Params defaults{};
    CHECK(static_cast<double>(sampleRange(SampleField::fill).def) == defaults.fill);
    CHECK(static_cast<double>(sampleRange(SampleField::blur).def) == defaults.blur);
    CHECK(static_cast<double>(sampleRange(SampleField::sift).def) == defaults.sift);
    CHECK(static_cast<double>(sampleRange(SampleField::comb).def) == defaults.comb);
    CHECK(static_cast<double>(sampleRange(SampleField::low).def) == defaults.low);
    CHECK(static_cast<double>(sampleRange(SampleField::high).def) == defaults.high);
    CHECK(static_cast<double>(sampleRange(SampleField::formant).def) == defaults.formant);
}

TEST_CASE("Spectral at its defaults plays the file as it is, in calls of any size", "[dsp][sample][spectral]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    for (const int chunk : {32, 1, 333}) {
        CAPTURE(chunk);
        const Take t = play(v, {0.0, 1.0}, v.frames, {}, 1.0, chunk);
        for (const auto* side : {&t.left, &t.right}) {
            const std::vector<float>& x = side == &t.left ? loop.left : loop.right;
            double error = 0.0;
            for (std::size_t i = 0; i < x.size(); ++i)
                error += std::pow(static_cast<double>((*side)[i]) - static_cast<double>(x[i]), 2.0);
            const double level = rms(x.data(), 0, x.size());
            CAPTURE(toDb(std::sqrt(error / static_cast<double>(x.size())) / level));
            CHECK(std::abs(toDb(rms(side->data(), 0, side->size()) / level)) < 0.01);
            CHECK(toDb(std::sqrt(error / static_cast<double>(x.size())) / level) < -90.0);
        }
    }
}

TEST_CASE("Spectral keeps a hit's onset, attack and level with nothing before it", "[dsp][sample][spectral]") {
    SampleReader reader;
    reader.prepare();
    constexpr std::uint32_t kSeeds = 6;
    for (const Hit hit : kHits) {
        // Seconds of file the body lasts (the hat has none past its attack).
        const double body = hit == Hit::kick ? 0.3 : hit == Hit::snare ? 0.2 : 0.0;
        for (const auto& [step, pitch] : {std::pair{1.0, 1.0}, std::pair{0.5, 1.0}, std::pair{0.25, 1.0},
                                          std::pair{1.0, 1.5}, std::pair{0.5, 0.75}, std::pair{2.0, 1.0}}) {
            CAPTURE(hitName(hit), step, pitch);
            double power = 0.0, referencePower = 0.0;
            for (std::uint32_t seed = 1; seed <= kSeeds; ++seed) {
                CAPTURE(seed);
                const auto x = hitFile(hit, kRate, 0.05, 0.6, seed);
                const SampleView v = monoView(x, kRate);
                const double onset = 0.05 * kRate;
                Rig<SpectralEngine> rig;
                rig.pitch = pitch;
                rig.seed = seed;
                const auto n = static_cast<std::size_t>(static_cast<double>(x.size()) / step);
                const Take t = rig.play(v, {0.0, step}, n);
                const auto tOn = static_cast<std::size_t>(onset / step);
                const double peak = peakAbs(t.left, tOn, tOn + frames(0.012));
                double filePeak = 0.0;
                for (std::size_t i = 0; i < frames(0.012); ++i) {
                    float l = 0.0f, r = 0.0f;
                    reader.read(v, onset + static_cast<double>(i) * pitch, pitch, l, r);
                    filePeak = std::max(filePeak, static_cast<double>(std::abs(l)));
                }
                const double preEcho = peakAbs(t.left, 0, tOn - frames(0.001));
                const double onsetError =
                    (static_cast<double>(firstAbove(t.left, 0.1)) - static_cast<double>(firstAbove(x, 0.1)) / step) /
                    kRate * 1000.0;
                CAPTURE(toDb(peak / filePeak), toDb(preEcho / peak), onsetError);
                CHECK(std::abs(toDb(peak / filePeak)) < 0.5);
                CHECK(toDb(preEcho / peak) < -60.0);
                CHECK(std::abs(onsetError) < 0.5);
                // The body against the file read where the head is, once the attack's frames have passed.
                const auto from = tOn +
                                  static_cast<std::size_t>((kAttackHoldSeconds + kAttackFadeSeconds) * kRate *
                                                           std::max(1.0, pitch / step)) +
                                  frames(0.04);
                const auto to = std::max(from, tOn + static_cast<std::size_t>(body * kRate / step));
                for (std::size_t i = from; i < to; ++i) {
                    float l = 0.0f, r = 0.0f;
                    reader.read(v, onset + static_cast<double>(i - tOn) * step, pitch, l, r);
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

TEST_CASE("Spectral holds the pitch at every speed, and at a standstill", "[dsp][sample][spectral]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    for (double step : {0.0, 0.25, 0.5, 1.0, 2.0, 4.0, -1.0, -0.5}) {
        for (double pitch : {1.0, 0.5, 1.5}) {
            CAPTURE(step, pitch);
            const Take t = play(v, {kRate * 2.5, step}, frames(0.5), {}, pitch);
            const double hz = strongest(t.left, frames(0.1), t.left.size(), 220.0 * pitch, kRate);
            CHECK(hz == Approx(220.0 * pitch).epsilon(0.001));
            CHECK(std::abs(toDb(toneLevel(t.left, frames(0.1), t.left.size(), hz, kRate) / 0.5)) < 0.1);
        }
    }
}

TEST_CASE("Low and High pass what their law passes", "[dsp][sample][spectral]") {
    const auto x = noise(4.0, 5);
    const SampleView v = monoView(x, kRate);
    SpectralEngine::Params p;
    p.low = 500.0;
    p.high = 4000.0;
    for (const double step : {1.0, 0.5}) {
        CAPTURE(step);
        const Take t = play(v, {kRate * 0.5, step}, frames(3.0), p);
        for (const auto& [lo, hi] : {std::pair{200.0, 400.0}, std::pair{530.0, 550.0}, std::pair{600.0, 3000.0},
                                     std::pair{3600.0, 3700.0}, std::pair{3800.0, 3900.0}, std::pair{4500.0, 8000.0}}) {
            double law = 0.0;
            int n = 0;
            for (double f = lo; f <= hi; f += 1.0, ++n)
                law += std::pow(spectralBandGain(f, p.low, p.high), 2.0);
            const double lawDb = 10.0 * std::log10(law / n + 1.0e-30);
            const double db = 10.0 * std::log10(bandPower(t.left, frames(0.2), t.left.size(), lo, hi) /
                                                bandPower(x, frames(0.5), frames(3.5), lo, hi));
            CAPTURE(lo, hi, db, lawDb);
            if (lawDb < -60.0)
                CHECK(db < -60.0);
            else
                CHECK(std::abs(db - lawDb) < (lawDb > -1.0 ? 0.5 : 1.0));
        }
    }
}

TEST_CASE("Comb's teeth and notches follow its law and keep the level", "[dsp][sample][spectral]") {
    const auto x = noise(4.0, 5);
    SampleView v = monoView(x, kRate, 400.0f);
    for (const double comb : {0.25, 0.5, 1.0}) {
        CAPTURE(comb);
        SpectralEngine::Params p;
        p.comb = comb;
        const Take t = play(v, {kRate * 0.5, 1.0}, frames(3.0), p);
        double ratio = 0.0;
        for (int k = 2; k <= 10; ++k)
            ratio +=
                10.0 * std::log10(bandPower(t.left, frames(0.2), t.left.size(), k * 400.0 - 12.0, k * 400.0 + 12.0) /
                                  bandPower(t.left, frames(0.2), t.left.size(), k * 400.0 + 188.0, k * 400.0 + 212.0));
        ratio /= 9.0;
        const double law = 20.0 * std::log10(spectralCombGain(800.0, 400.0, comb) /
                                             std::max(1.0e-9, spectralCombGain(1000.0, 400.0, comb)));
        const double level =
            toDb(rms(t.left.data(), frames(0.2), t.left.size()) / rms(x.data(), frames(0.5), frames(3.5)));
        CAPTURE(ratio, law, level);
        if (law < 20.0)
            CHECK(std::abs(ratio - law) < 1.0);
        else
            CHECK(ratio > 30.0);
        CHECK(std::abs(level) < 1.0);
    }
}

TEST_CASE("Sift keeps the loudest peaks and drops those under its threshold", "[dsp][sample][spectral]") {
    std::vector<float> two(frames(4.0));
    for (std::size_t i = 0; i < two.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        two[i] = static_cast<float>(0.5 * std::sin(kTau * 440.0 * t) + 0.05 * std::sin(kTau * 1500.0 * t));
    }
    const SampleView v = monoView(two, kRate);
    for (const double sift : {0.0, 0.5, 0.9})
        for (const double step : {1.0, 0.5}) {
            CAPTURE(sift, step);
            SpectralEngine::Params p;
            p.sift = sift;
            const Take t = play(v, {kRate * 0.5, step}, frames(3.0), p);
            const double loud = toDb(toneLevel(t.left, frames(0.2), t.left.size(), 440.0, kRate) / 0.5);
            const double quiet = toDb(toneLevel(t.left, frames(0.2), t.left.size(), 1500.0, kRate) / 0.05);
            // 20 dB under the loudest: kept over the threshold and its knee, gone under them.
            const bool kept = -20.0 >= spectralSiftThresholdDb(sift);
            CAPTURE(loud, quiet, kept);
            CHECK(std::abs(loud) < 0.1);
            if (kept)
                CHECK(std::abs(quiet) < 0.1);
            else
                CHECK(quiet < -60.0);
        }
}

TEST_CASE("Blur holds a bin's level for its law's time, the tone and its level kept", "[dsp][sample][spectral]") {
    // A 1 kHz burst faded in and out over 20 ms, the head through it at the file's speed.
    std::vector<float> x(frames(4.0), 0.0f);
    constexpr double a = 0.25, b = 1.0, fade = 0.02;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        if (t < a || t > b)
            continue;
        const double g = t < a + fade   ? 0.5 - 0.5 * std::cos(0.5 * kTau * (t - a) / fade)
                         : t > b - fade ? 0.5 - 0.5 * std::cos(0.5 * kTau * (b - t) / fade)
                                        : 1.0;
        x[i] = static_cast<float>(0.5 * g * std::sin(kTau * 1000.0 * t));
    }
    const SampleView v = monoView(x, kRate);
    for (const double blur : {0.1, 0.25, 0.5, 0.75}) {
        CAPTURE(blur);
        SpectralEngine::Params p;
        p.blur = blur;
        const Take t = play(v, {kRate * 0.1, 1.0}, frames(3.5), p);
        const double stop = (b - 0.1) * kRate, tau = spectralBlurSeconds(blur);
        const auto level = [&](double at) {
            const auto s = static_cast<std::size_t>(stop + at * kRate);
            return rms(t.left.data(), s - 960, s + 960);
        };
        const double t1 = 0.06, t2 = t1 + tau;
        const double measured = (t2 - t1) / std::log(level(t1) / level(t2));
        const double steady = toDb(rms(t.left.data(), frames(0.4), frames(0.7)) / (0.5 / std::sqrt(2.0)));
        const auto from = static_cast<std::size_t>(stop + 0.05 * kRate),
                   to = static_cast<std::size_t>(stop + (0.05 + std::min(tau, 0.5)) * kRate);
        const double purity =
            toneLevel(t.left, from, to, 1000.0, kRate) / std::sqrt(2.0) / rms(t.left.data(), from, to);
        CAPTURE(measured, tau, steady, purity);
        CHECK(measured == Approx(tau).epsilon(0.05));
        CHECK(std::abs(steady) < 0.3);
        CHECK(purity > 0.9);
    }
}

TEST_CASE("Fill turns a tone to noise at its level", "[dsp][sample][spectral]") {
    const auto tone = sine(1000.0, kRate, 4.0);
    const SampleView v = monoView(tone, kRate);
    for (const double step : {1.0, 0.5, 0.0}) {
        double last = 1.0;
        for (const double fill : {0.0, 0.25, 0.5, 1.0}) {
            CAPTURE(step, fill);
            SpectralEngine::Params p;
            p.fill = fill;
            const Take t = play(v, {kRate * 0.5, step}, frames(2.0), p);
            const double level = toDb(rms(t.left.data(), frames(0.2), t.left.size()) / (0.5 / std::sqrt(2.0)));
            const double kept = toneLevel(t.left, frames(0.2), t.left.size(), 1000.0, kRate) / 0.5;
            CAPTURE(level, toDb(kept));
            CHECK(std::abs(level) < 1.5);
            CHECK(kept <= last + 1.0e-3);
            if (fill == 0.0)
                CHECK(std::abs(toDb(kept)) < 0.1);
            if (fill == 1.0)
                CHECK(toDb(kept) < -20.0);
            last = kept;
        }
    }
}

TEST_CASE("Formant moves the spectrum's envelope, not its partials", "[dsp][sample][spectral]") {
    // Noise under a one-pole low-pass at 1 kHz: moved by a ratio r, the envelope's gain at f is its own at f / r.
    const auto x = noise(4.0, 11, 1000.0);
    const SampleView v = monoView(x, kRate);
    for (const double semitones : {12.0, -12.0}) {
        CAPTURE(semitones);
        SpectralEngine::Params p;
        p.formant = semitones;
        const Take t = play(v, {kRate * 0.5, 1.0}, frames(3.0), p);
        const double r = std::exp2(semitones / 12.0);
        for (const double hz : {2000.0, 4000.0}) {
            const double db = 10.0 * std::log10(bandPower(t.left, frames(0.2), t.left.size(), hz * 0.9, hz * 1.1) /
                                                bandPower(x, frames(0.5), frames(3.5), hz * 0.9, hz * 1.1));
            const double law = 20.0 * std::log10(std::sqrt(1.0 + std::pow(hz / 1000.0, 2.0)) /
                                                 std::sqrt(1.0 + std::pow(hz / r / 1000.0, 2.0)));
            CAPTURE(hz, db, law);
            CHECK(std::abs(db - law) < 1.0);
        }
    }
    // A tone keeps its pitch however its envelope moves.
    const auto tone = sine(440.0, kRate, 4.0);
    SpectralEngine::Params p;
    p.formant = 12.0;
    const Take t = play(monoView(tone, kRate), {kRate * 0.5, 0.5}, frames(1.0), p);
    CHECK(strongest(t.left, frames(0.2), t.left.size(), 440.0, kRate) == Approx(440.0).epsilon(0.001));
}

TEST_CASE("Spectral's seed places its frames and decides Fill's draws", "[dsp][sample][spectral]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    const auto take = [&](std::uint32_t seed, double fill) {
        Rig<SpectralEngine> rig;
        rig.seed = seed;
        rig.params.fill = fill;
        return rig.play(v, {kRate * 0.2, 0.5}, frames(0.5));
    };
    const Take a = take(7, 0.5), b = take(7, 0.5), c = take(8, 0.5);
    CHECK(a.left == b.left);
    CHECK(a.right == b.right);
    CHECK(a.left != c.left);
    // Voices started together make their frames at different samples.
    SpectralEngine e7, e8;
    e7.prepare(kRate);
    e8.prepare(kRate);
    e7.start(v, {0.0, 1.0}, kRate, 7);
    e8.start(v, {0.0, 1.0}, kRate, 8);
    std::vector<float> l(1), r(1);
    std::vector<std::int64_t> made7, made8;
    for (int i = 0; i < 2048; ++i) {
        e7.render(v, {static_cast<double>(i), 1.0}, kRate, 1.0, {}, l.data(), r.data(), 1);
        e8.render(v, {static_cast<double>(i), 1.0}, kRate, 1.0, {}, l.data(), r.data(), 1);
        made7.push_back(e7.framesMade());
        made8.push_back(e8.framesMade());
    }
    CHECK(made7 != made8);
}

TEST_CASE("Mono is the two sides' average", "[dsp][sample][spectral]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    Rig<SpectralEngine> a, b;
    const Take stereo = a.play(v, {0.0, 1.0}, frames(1.0));
    const Take mono = b.play(v, {0.0, 1.0}, frames(1.0), 32, true);
    double worst = 0.0;
    for (std::size_t i = 0; i < mono.left.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(mono.left[i]) -
                                         0.5 * (static_cast<double>(stereo.left[i]) + stereo.right[i])));
    CHECK(worst < 1.0e-5);
    // Stretched, the sides' phases are locked to their peaks together: the average's level, near enough.
    Rig<SpectralEngine> c, d;
    const Take wide = c.play(v, {0.0, 0.6}, frames(1.0));
    const Take one = d.play(v, {0.0, 0.6}, frames(1.0), 32, true);
    std::vector<float> average(wide.left.size());
    for (std::size_t i = 0; i < average.size(); ++i)
        average[i] = 0.5f * (wide.left[i] + wide.right[i]);
    CHECK(std::abs(toDb(rms(one.left.data(), 0, one.left.size()) / rms(average.data(), 0, average.size()))) < 0.5);
}

TEST_CASE("A mono file at another rate sounds at its own pitch", "[dsp][sample][spectral]") {
    for (double fileRate : {44100.0, 96000.0, 22050.0}) {
        CAPTURE(fileRate);
        const auto tone = sine(330.0, fileRate, 4.0);
        const SampleView v = monoView(tone, fileRate);
        const Take t = play(v, {fileRate * 1.0, 0.7 * fileRate / kRate}, frames(0.5));
        const double hz = strongest(t.left, frames(0.1), t.left.size(), 330.0, kRate);
        CHECK(hz == Approx(330.0).epsilon(0.001));
        CHECK(std::abs(toDb(toneLevel(t.left, frames(0.1), t.left.size(), hz, kRate) / 0.5)) < 0.1);
    }
}

TEST_CASE("A tone that would fold back when pitched up is filtered out", "[dsp][sample][spectral]") {
    // 9 kHz four times up is 36 kHz, which would fold back to 12 kHz.
    const auto tone = sine(9000.0, kRate, 2.0);
    const SampleView v = monoView(tone, kRate);
    for (double step : {1.0, 0.0}) {
        const Take t = play(v, {kRate * 0.5, step}, frames(0.25), {}, 4.0);
        CAPTURE(step, toDb(rms(t.left.data(), 0, t.left.size()) / (0.5 / std::sqrt(2.0))));
        CHECK(toDb(rms(t.left.data(), 0, t.left.size()) / (0.5 / std::sqrt(2.0))) < -60.0);
    }
}

TEST_CASE("At 96 and 192 kHz Spectral makes its frames at 48 kHz and plays as it does there",
          "[dsp][sample][spectral]") {
    std::int64_t base = 0;
    for (const double rate : {48000.0, 96000.0, 192000.0}) {
        CAPTURE(rate);
        const auto tone = sine(1000.0, kRate, 4.0);
        const SampleView v = monoView(tone, kRate);
        Rig<SpectralEngine> rig(rate);
        const Take t = rig.play(v, {kRate * 0.5, 0.5 * kRate / rate}, frames(1.0, rate), 32);
        CHECK(rig.engine->decimation() == spectralDecimation(rate));
        CHECK(rig.engine->frameSize() == kSpectralMaxFrame);
        const std::int64_t made = rig.engine->framesMade();
        if (rate == 48000.0)
            base = made;
        CHECK(std::abs(made - base) <= 1);
        const double hz = strongest(t.left, frames(0.1, rate), t.left.size(), 1000.0, rate);
        CHECK(hz == Approx(1000.0).epsilon(0.001));
        CHECK(std::abs(toDb(toneLevel(t.left, frames(0.1, rate), t.left.size(), hz, rate) / 0.5)) < 0.1);
    }
}

TEST_CASE("Step -0 holds and reads backwards; +0 holds and reads forwards", "[dsp][sample][spectral]") {
    const auto x = saw(110.0, kRate, 3.0);
    const SampleView v = monoView(x, kRate);
    for (double step : {0.0, -0.0}) {
        const Take t = play(v, {kRate * 1.5, step}, frames(0.5));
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
          "[dsp][sample][spectral]") {
    for (const double hz : {110.0, 440.0, 2000.0}) {
        const std::vector<float> tone = sine(hz, kRate, 6.0);
        std::vector<float> late(frames(7.0), 0.0f); // silence, then the tone from an onset at 1 s
        std::copy(tone.begin(), tone.end(), late.begin() + static_cast<std::ptrdiff_t>(frames(1.0)));
        const SampleView fromZero = monoView(tone, kRate), onset = monoView(late, kRate);
        for (const double step : {0.0, 0.25, 1.0, 4.0})
            for (const int where : {0, 1, 2}) {
                CAPTURE(hz, step, where);
                const double at = where == 0 ? 0.0 : where == 1 ? kRate * 0.1 : kRate * 1.0;
                const Take t = play(where == 2 ? onset : fromZero, {at, step}, frames(1.0));
                const double db = toDb(rms(t.left.data(), frames(0.3), frames(0.9)) / (0.5 / std::sqrt(2.0)));
                CAPTURE(db);
                CHECK(std::abs(db) < 1.0);
            }
    }
}

TEST_CASE("A head that stays holds what is where it is around an onset, forwards and backwards",
          "[dsp][sample][spectral]") {
    // A quiet 220 Hz tone, then a loud 110 Hz one from an onset at 1 s. From the start nothing before it is read, so a
    // head on the onset closer to it than an attack's lead and a whole frame (44 ms at 48 kHz, read at the pitch)
    // plays it and holds what follows it: the loud tone forwards, the quiet one backwards. Further off it never
    // reaches the onset and holds the tone it is in.
    std::vector<float> x(frames(3.0));
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        x[i] =
            static_cast<float>(i < frames(1.0) ? 0.1 * std::sin(kTau * 220.0 * t) : 0.5 * std::sin(kTau * 110.0 * t));
    }
    const SampleView v = monoView(x, kRate);
    OnsetFinder finder;
    finder.prepare();
    const double onset = finder.next(v, kRate * 0.9, kRate * 1.1);
    REQUIRE(onset != OnsetFinder::kNone);
    for (const double pitch : {1.0, 2.0}) {
        const double on = (kAttackLeadSeconds * kRate + kSpectralMaxFrame) * pitch;
        for (const double step : {0.0, -0.0})
            for (const double ms : {-120.0, -60.0, -20.0, -2.0, 0.0, 2.0, 5.0, 20.0, 60.0, 120.0}) {
                const double head = onset + ms * 1.0e-3 * kRate;
                const bool forwards = !std::signbit(step);
                const bool loud = forwards ? head >= onset - on : head > onset + on;
                CAPTURE(pitch, forwards, ms, loud);
                const Take t = play(v, {head, step}, frames(1.0), {}, pitch);
                const double db =
                    toDb(rms(t.left.data(), frames(0.3), t.left.size()) / ((loud ? 0.5 : 0.1) / std::sqrt(2.0)));
                CAPTURE(db);
                CHECK(std::abs(db) < 1.0);
            }
    }
}

TEST_CASE("Backwards from a view whose first is past zero, nothing before first is read", "[dsp][sample][spectral]") {
    const Loop loop = hitLoop(kRate);
    std::vector<float> l = loop.left, r = loop.right;
    const std::size_t first = frames(0.5);
    for (std::size_t i = 0; i < first; ++i)
        l[i] = r[i] = std::numeric_limits<float>::quiet_NaN();
    SampleView v = stereoView(l, r, kRate);
    v.first = first;
    for (const double pitch : {1.0, 2.0}) {
        CAPTURE(pitch);
        const Take t = play(v, {kRate * 1.2, -1.0}, frames(2.0), {}, pitch);
        CHECK(allFinite(t, 4.0));
        // Past first (0.7 s in) and the frames still reading before it there is nothing left to read.
        CHECK(rms(t.left.data(), frames(0.8), t.left.size()) < 1.0e-6);
    }
}

TEST_CASE("A live view: frames given up by End and First are never read", "[dsp][sample][spectral]") {
    // A frame reads all it plays when it is made: what a move gives up is spoiled at once.
    const Loop loop = hitLoop(kRate);
    for (const bool forward : {true, false}) {
        CAPTURE(forward);
        std::vector<float> l = loop.left, r = loop.right;
        SampleView v = stereoView(l, r, kRate);
        Rig<SpectralEngine> rig;
        const SampleHead head{forward ? kRate * 0.2 : kRate * 1.8, forward ? 0.5 : -0.5};
        const Take t =
            rig.play(v, head, frames(1.0), 32, false, [&](int call, std::size_t, SampleView& view, SampleHead&) {
                if (call == 0)
                    return;
                std::size_t from = 0, to = 0;
                if (forward) {
                    to = view.frames;
                    view.frames = std::max<std::size_t>(view.frames - 300, frames(0.25));
                    from = view.frames;
                } else {
                    from = view.first;
                    view.first = std::min<std::size_t>(view.first + 300, frames(1.75));
                    to = view.first;
                }
                for (std::size_t i = from; i < to; ++i)
                    l[i] = r[i] = std::numeric_limits<float>::quiet_NaN();
            });
        CHECK(allFinite(t, 4.0));
    }
}

TEST_CASE("Moving the loop under the head never moves a read already sounding", "[dsp][sample][spectral]") {
    // The loop's start moves past the head, which the caller folds into the new loop.
    const std::vector<float> x = sine(110.0, kRate, 1.0);
    for (const std::size_t when : {20000u, 25000u, 30720u, 35000u}) {
        CAPTURE(when);
        SampleView v = monoView(x, kRate);
        v.wrap = LoopWrap::loop;
        v.loopA = 9600.0;
        v.loopB = 14400.0;
        Rig<SpectralEngine> rig;
        const Take t = rig.play(v, {0.0, 1.0}, frames(0.85), 32, false,
                                [&](int, std::size_t at, SampleView& view, SampleHead& head) {
                                    if (at < when || view.loopA == 12000.0)
                                        return;
                                    view.loopA = 12000.0;
                                    head.position = foldIntoLoop(loopSpan(view), head.position);
                                });
        CHECK(largestStep(t.left, 1, t.left.size()) < kCellStepBound);
    }
}

TEST_CASE("First, End and the loop moved every call, looping or ping-pong, never click", "[dsp][sample][spectral]") {
    for (const int moving : {0, 1, 2})
        for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong})
            for (const double step : {1.0, -1.0, 2.0})
                for (const double semitones : {0.0, 12.0}) {
                    CAPTURE(moving, static_cast<int>(wrap), step, semitones);
                    CHECK(largestStepWhileMoving<SpectralEngine>(moving, wrap, step, semitones) < kCellStepBound);
                }
}

TEST_CASE("A loop longer than a frame plays through its seam without a click; a shorter one reads only itself",
          "[dsp][sample][spectral]") {
    // A loop of whole periods: through the seam the tone goes on unbroken.
    const auto tone = sine(200.0, kRate, 3.0);
    SampleView v = monoView(tone, kRate);
    v.loopA = kRate * 0.5;
    v.loopB = kRate * 0.5 + 240.0 * 50.0; // 50 periods: 0.25 s
    v.wrap = LoopWrap::loop;
    const double smooth = roughness(sine(200.0, kRate, 0.1), 0, frames(0.1));
    for (double step : {1.0, 0.6, 1.7}) {
        CAPTURE(step);
        const Take t = play(v, {kRate * 0.6, step}, frames(1.5));
        CHECK(roughness(t.left, frames(0.05), t.left.size()) < 2.0 * smooth);
        CHECK(std::abs(toDb(toneLevel(t.left, frames(0.05), t.left.size(), 200.0, kRate) / 0.5)) < 0.5);
    }
    // Any other loop longer than a frame: its seam is crossed over, the head still or moving, the start beside it.
    const auto low = sine(110.0, kRate, 3.0);
    for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong})
        for (const double length : {4200.0, 6000.0, 9000.0})
            for (const double step : {1.0, 0.0, -1.0}) {
                CAPTURE(static_cast<int>(wrap), length, step);
                SampleView s = monoView(low, kRate);
                s.loopA = kRate;
                s.loopB = kRate + length;
                s.wrap = wrap;
                const Take t = play(s, {kRate + 2000.0, step}, frames(1.0), {}, 2.0);
                CHECK(largestStep(t.left, 1, t.left.size()) < kCellStepBound);
            }
    // A loop shorter than a frame, with nothing readable outside it.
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
            const Take t = play(s, {static_cast<double>(a) + 100.0, step}, frames(0.5));
            CHECK(allFinite(t, 4.0));
            CHECK(rms(t.left.data(), frames(0.1), t.left.size()) > 0.1);
        }
    }
}

TEST_CASE("A start between two hits sounds nothing from before it", "[dsp][sample][spectral]") {
    // A loud 3 kHz tone up to the start, then quiet 200 Hz: what the take holds at 3 kHz came from before the start.
    std::vector<float> x(frames(2.0), 0.0f);
    const std::size_t start = frames(1.0);
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        x[i] = static_cast<float>(i < start ? 0.5 * std::sin(kTau * 3000.0 * t) : 0.1 * std::sin(kTau * 200.0 * t));
    }
    const SampleView v = monoView(x, kRate);
    for (double step : {0.0, 0.25, 1.0}) {
        for (double pitch : {1.0, 0.5}) {
            CAPTURE(step, pitch);
            const Take t = play(v, {static_cast<double>(start), step}, frames(0.5), {}, pitch);
            const double leak = toneLevel(t.left, 0, t.left.size(), 3000.0 * pitch, kRate);
            CAPTURE(toDb(leak / 0.5));
            CHECK(toDb(leak / 0.5) < -60.0);
        }
    }
}

TEST_CASE("A jump of the head crosses over without a click", "[dsp][sample][spectral]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    const double smooth = roughness(sine(220.0, kRate, 0.1), 0, frames(0.1));
    for (double step : {1.0, 0.5, 0.25, 0.0, -1.0, 2.0}) {
        CAPTURE(step);
        Rig<SpectralEngine> rig;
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
          "[dsp][sample][spectral]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    const double smooth = roughness(sine(220.0, kRate, 0.1), 0, frames(0.1));
    const std::size_t n = frames(1.0);
    Rig<SpectralEngine> steady;
    steady.play(v, {kRate * 2.0, 0.5}, n);
    const std::int64_t base = steady.engine->framesMade();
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
        Rig<SpectralEngine> rig;
        const Take t = rig.play(v, {kRate * 2.0, 0.5}, n, m.chunk, false, m.each);
        CHECK(std::abs(rig.engine->framesMade() - base) <= 1);
        CAPTURE(roughness(t.left, frames(0.05), n) / smooth);
        CHECK(roughness(t.left, frames(0.05), n) < 2.0 * smooth);
    }
}

TEST_CASE("A 6 Hz vibrato on the pitch has no steps", "[dsp][sample][spectral]") {
    const auto tone = sine(220.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    for (int chunk : {32, 1}) {
        CAPTURE(chunk);
        Rig<SpectralEngine> rig;
        const Take t = rig.play(v, {kRate * 1.0, 0.5}, frames(1.0), chunk, false,
                                [&](int, std::size_t at, SampleView&, SampleHead&) {
                                    const double cents = 50.0 * std::sin(kTau * 6.0 * static_cast<double>(at) / kRate);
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
        CAPTURE(worst);
        CHECK(worst < 0.01);
        CHECK(roughness(t.left, frames(0.05), t.left.size()) <
              2.0 * roughness(sine(220.0 * std::exp2(50.0 / 1200.0), kRate, 0.1), 0, frames(0.1)));
    }
}

TEST_CASE("No frame reads what a move gave up once its crossing is over, while First, End and a loop between frames "
          "move",
          "[dsp][sample][spectral]") {
    const std::vector<float> x = sine(110.0, kRate, 3.0);
    SpectralEngine::Params p;
    p.blur = 0.5;
    p.formant = 3.0;
    for (const LoopWrap wrap : {LoopWrap::none, LoopWrap::loop, LoopWrap::pingPong})
        for (const double step : {0.67, -0.67})
            for (const double semitones : {0.0, 19.0}) {
                CAPTURE(wrap, step, semitones);
                int spoiled = 0;
                float loudest = 0.0f;
                CHECK(nonFiniteWhileMoving<SpectralEngine>(
                          x, p, wrap, step, semitones, [](const SampleView& v) { return v; }, spoiled, loudest) == 0);
                CHECK(spoiled > 10);
                CHECK(loudest > 0.1f);
            }
}

TEST_CASE("Spectral's parameters swept every call stay finite and bounded", "[dsp][sample][spectral]") {
    const Loop loop = hitLoop(kRate);
    SampleView v = stereoView(loop.left, loop.right, kRate);
    v.loopA = kRate * 0.3;
    v.loopB = kRate * 1.3;
    v.wrap = LoopWrap::pingPong;
    Noise noise{99};
    for (int chunk : {32, 7, 1}) {
        CAPTURE(chunk);
        Rig<SpectralEngine> rig;
        const Take t = rig.play(v, {kRate * 0.1, 1.0}, frames(1.5), chunk, false,
                                [&](int call, std::size_t, SampleView&, SampleHead& h) {
                                    auto& p = rig.params;
                                    p.fill = 1.2 * noise.next();
                                    p.blur = 1.2 * noise.next();
                                    p.sift = 1.2 * noise.next();
                                    p.low = 20000.0 * (0.5 + 0.5 * noise.next());
                                    p.high = 20000.0 * (0.5 + 0.5 * noise.next());
                                    p.comb = 1.2 * noise.next();
                                    p.formant = 30.0 * noise.next();
                                    if (call % 97 == 0)
                                        p.blur = std::numeric_limits<double>::quiet_NaN();
                                    if (call % 89 == 0)
                                        p.formant = std::numeric_limits<double>::infinity();
                                    rig.pitch = std::exp2(3.0 * noise.next());
                                    h.step = 4.0 * noise.next();
                                    if (call % 50 == 0)
                                        h.position = kRate * (1.0 + noise.next());
                                });
        CHECK(allFinite(t, 4.0));
    }
}

TEST_CASE("The report holds where the newest frame reads, whether it is an attack, and its spectrum",
          "[dsp][sample][spectral]") {
    const auto tone = sine(1000.0, kRate, 6.0);
    const SampleView v = monoView(tone, kRate);
    Rig<SpectralEngine> rig;
    SpectralEngine::Report report;
    double farthest = 0.0;
    rig.play(v, {kRate * 3.0, 0.5}, frames(0.5), 32, false, [&](int call, std::size_t, SampleView&, SampleHead& head) {
        rig.engine->report(report);
        if (call > 10)
            farthest = std::max(farthest, std::abs(static_cast<double>(report.position) - head.position));
    });
    CHECK(report.frameSize == kSpectralMaxFrame);
    CHECK(static_cast<double>(report.span) == Approx(kSpectralMaxFrame / 2));
    CHECK(farthest < kSpectralMaxFrame);
    CHECK(report.coherence > 0.95f);
    CHECK_FALSE(report.attack);
    int loudest = 0;
    for (int i = 1; i < SpectralEngine::kReportBands; ++i)
        if (report.level[static_cast<std::size_t>(i)] > report.level[static_cast<std::size_t>(loudest)])
            loudest = i;
    CHECK(std::abs(std::log2(SpectralEngine::reportHz(loudest) / 1000.0)) < 0.15);
    CHECK(static_cast<double>(report.level[static_cast<std::size_t>(loudest)]) == Approx(toDb(0.5)).margin(1.0));
    // At a hit the newest frame reads its attack.
    const auto hit = hitFile(Hit::snare, kRate, 0.2, 0.6, 1);
    Rig<SpectralEngine> hits;
    bool attack = false;
    hits.play(monoView(hit, kRate), {0.0, 0.5}, frames(0.6), 32, false,
              [&](int, std::size_t, SampleView&, SampleHead&) {
                  hits.engine->report(report);
                  attack = attack || report.attack;
              });
    CHECK(attack);
}
