// SPDX-License-Identifier: GPL-3.0-or-later
// The additive bank: the analysis into partials, noise and onsets, the law its parameters follow, and the engine
// that plays it at any speed, each held to the file it came from.
#include "SampleHits.h"
#include "SampleMoves.h"

#include <catch2/catch_test_macros.hpp>
#include <hba/core/sample_engine_params.h>
#include <hba/dsp/partial_engine.h>
#include <hba/dsp/partial_law.h>
#include <hba/dsp/partial_model.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <random>
#include <vector>

using namespace hba::dsp;
using namespace hba::dsp::test;

namespace {

constexpr double kTau = 2.0 * 3.14159265358979323846;
constexpr double kRate = 48000.0;

static_assert(kPartialLimit == hba::core::kPartialLimit, "the bank's limit is the Partials row's maximum");
static_assert(hba::core::sampleRange(hba::core::SampleField::partials).max == static_cast<float>(kPartialLimit));
static_assert(hba::core::sampleRange(hba::core::SampleField::noise).max == 2.0f);
static_assert(hba::core::sampleRange(hba::core::SampleField::shift).max == 1000.0f);
static_assert(hba::core::sampleRange(hba::core::SampleField::formant).max ==
              static_cast<float>(hba::dsp::kFormantLimitDb));

// The Additive rows' defaults, as a product plays them.
PartialParams rowDefaults() {
    using hba::core::SampleField;
    using hba::core::sampleRange;
    PartialParams p;
    p.partials = sampleRange(SampleField::partials).def;
    p.wobble = sampleRange(SampleField::wobble).def;
    p.oddEven = sampleRange(SampleField::oddEven).def;
    p.inharmonic = sampleRange(SampleField::inharmonic).def;
    p.shift = sampleRange(SampleField::shift).def;
    p.noise = sampleRange(SampleField::noise).def;
    p.formant = sampleRange(SampleField::formant).def;
    return p;
}

struct Setup {
    double position = 0.0;
    double step = 1.0;
    double rate = kRate;
    double pitch = 1.0;
    PartialParams params = rowDefaults();
    int block = 32;
    std::uint32_t seed = 7;
    bool stereo = true;
};

struct Take {
    std::vector<float> left, right;
};

struct Call {
    int index = 0;
    std::size_t done = 0;
    SampleHead& head;
    PartialView& view;
    Setup& setup;
};

struct NoChange {
    void operator()(Call&) const {}
};

// Plays `frames` samples from s.position, the head moving s.step a sample; `each` may change the head, the view or
// the setup before every call, as a caller would.
template <typename Each = NoChange> Take play(PartialView view, Setup s, std::size_t frames, Each&& each = {}) {
    PartialEngine engine;
    engine.prepare(192000.0);
    SampleHead head{s.position, s.step};
    engine.start(view, head, s.rate, s.seed);
    Take t;
    t.left.assign(frames, 0.0f);
    t.right.assign(frames, 0.0f);
    int index = 0;
    for (std::size_t done = 0; done < frames; ++index) {
        Call call{index, done, head, view, s};
        each(call);
        const int n = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(s.block), frames - done));
        head.step = s.step;
        engine.render(view, head, s.rate, s.pitch, s.params, t.left.data() + done,
                      s.stereo ? t.right.data() + done : nullptr, n);
        head.position += s.step * n;
        done += static_cast<std::size_t>(n);
    }
    return t;
}

PartialModel analyse(const SampleView& v) {
    PartialModel m;
    REQUIRE(analysePartials(v, m) == PartialAnalysis::done);
    return m;
}

// The level of a sine at `hz` in y[from, to) (a least-squares fit), in dB re `amplitude`.
double toneDb(const std::vector<float>& y, std::size_t from, std::size_t to, double hz, double rate, double amplitude) {
    std::complex<double> acc{};
    for (std::size_t i = from; i < to; ++i)
        acc += static_cast<double>(y[i]) * std::polar(1.0, -kTau * hz * static_cast<double>(i) / rate);
    return toDb(2.0 * std::abs(acc) / static_cast<double>(to - from) / amplitude);
}

// The frequency of the partial near `guess` in y[from, to): the slope of its phase across Hann-windowed blocks.
double toneHz(const std::vector<float>& y, std::size_t from, std::size_t to, double rate, double guess) {
    constexpr std::size_t kBlock = 2048, kHop = 512;
    std::vector<double> phases;
    for (std::size_t b = from; b + kBlock <= to; b += kHop) {
        std::complex<double> acc{};
        for (std::size_t i = 0; i < kBlock; ++i) {
            const double w = 0.5 - 0.5 * std::cos(kTau * (static_cast<double>(i) + 0.5) / kBlock);
            acc +=
                w * static_cast<double>(y[b + i]) * std::polar(1.0, -kTau * guess * static_cast<double>(b + i) / rate);
        }
        double p = std::arg(acc);
        if (!phases.empty())
            while (p - phases.back() > kTau / 2)
                p -= kTau;
        if (!phases.empty())
            while (p - phases.back() < -kTau / 2)
                p += kTau;
        phases.push_back(p);
    }
    const auto n = static_cast<double>(phases.size());
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (std::size_t i = 0; i < phases.size(); ++i) {
        const auto x = static_cast<double>(i);
        sx += x;
        sy += phases[i];
        sxx += x * x;
        sxy += x * phases[i];
    }
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    return guess + slope / kTau * rate / static_cast<double>(kHop);
}

double cents(double hz, double reference) { return 1200.0 * std::log2(hz / reference); }

// Each period's frequency, from upward zero crossings found to a fraction of a sample.
std::vector<double> periodHz(const std::vector<float>& y, std::size_t from, std::size_t to, double rate) {
    std::vector<double> crossings, out;
    for (std::size_t i = from + 1; i < to; ++i)
        if (y[i - 1] < 0.0f && y[i] >= 0.0f)
            crossings.push_back(static_cast<double>(i - 1) + y[i - 1] / (y[i - 1] - y[i]));
    for (std::size_t i = 1; i < crossings.size(); ++i)
        out.push_back(rate / (crossings[i] - crossings[i - 1]));
    return out;
}

// The largest second difference in y[from, to): a click stands far above a tone's own.
double bend(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double most = 0.0;
    for (std::size_t i = std::max<std::size_t>(from, 2); i < to; ++i)
        most = std::max(most, std::abs(static_cast<double>(y[i]) - 2.0 * y[i - 1] + y[i - 2]));
    return most;
}

double peak(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double most = 0.0;
    for (std::size_t i = from; i < to; ++i)
        most = std::max(most, static_cast<double>(std::abs(y[i])));
    return most;
}

std::size_t seconds(double s, double rate = kRate) { return static_cast<std::size_t>(s * rate); }

// A tone of `count` harmonics of f0 (harmonic k at 0.3 / k), with optional vibrato.
std::vector<float> harmonicTone(double f0, double rate, double length, int count, double vibratoCents = 0.0,
                                double vibratoHz = 0.0) {
    std::vector<float> x(seconds(length, rate));
    double phase = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / rate;
        double v = 0.0;
        for (int k = 1; k <= count; ++k)
            v += 0.3 / k * std::sin(k * phase);
        x[i] = static_cast<float>(v);
        phase += kTau * f0 * std::exp2(vibratoCents / 1200.0 * std::sin(kTau * vibratoHz * t)) / rate;
    }
    return x;
}

const std::vector<std::size_t>& loopOnsets() {
    static const std::vector<std::size_t> onsets = hitLoop(kRate).onsets;
    return onsets;
}

} // namespace

TEST_CASE("The analysis finds each hit's onset and keeps its body, attack and silence", "[dsp][partial]") {
    for (const Hit hit : kHits) {
        CAPTURE(hitName(hit));
        const auto x = hitFile(hit, kRate);
        const SampleView v = monoView(x, kRate);
        const PartialModel m = analyse(v);
        const PartialView pv{&m, v};
        const std::size_t onset = seconds(0.05);
        REQUIRE(m.onsets.size() == 1);
        CHECK(std::abs(static_cast<double>(m.onsets[0]) - static_cast<double>(onset)) <= 0.001 * kRate);

        const double length = hit == Hit::kick ? 0.45 : hit == Hit::snare ? 0.3 : 0.06;
        const std::size_t b0 = onset + seconds(0.03), b1 = onset + seconds(length);
        // The body as the bank plays it on average: its noise is drawn anew each time.
        double power = 0.0;
        std::vector<float> first;
        for (std::uint32_t seed = 1; seed <= 8; ++seed) {
            Setup s;
            s.seed = seed;
            s.stereo = false;
            const Take t = play(pv, s, x.size());
            const double r = rms(t.left.data(), b0, b1);
            power += r * r / 8.0;
            if (seed == 1)
                first = t.left;
        }
        CHECK(std::abs(toDb(std::sqrt(power)) - toDb(rms(x.data(), b0, b1))) <= 0.5);

        const double attackX = peak(x, onset, onset + seconds(0.015));
        const double attackY = peak(first, onset, onset + seconds(0.015));
        CHECK(std::abs(toDb(attackY) - toDb(attackX)) <= 1.0);
        const auto rise = [&](const std::vector<float>& y, double top) {
            for (std::size_t i = 0; i < y.size(); ++i)
                if (std::abs(y[i]) > 0.1 * top)
                    return static_cast<double>(i);
            return -1.0;
        };
        CHECK(std::abs(rise(first, attackY) - rise(x, attackX)) <= 0.001 * kRate);
        CHECK(toDb(peak(first, 0, onset)) <= toDb(attackY) - 40.0);
    }
}

TEST_CASE("A kick's falling pitch is a partial, not noise", "[dsp][partial]") {
    const auto x = hitFile(Hit::kick, kRate);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    REQUIRE(m.slots >= 1);
    const auto& seg = m.segments.back();
    // The strongest slot follows 50 + 100 exp(-t / 30 ms) Hz at 0.9 exp(-t / 150 ms) from 20 ms after the onset
    // (the attack plays the file before that). An 85 ms window reads a sweep this fast up to 50 cents sharp, as it
    // averages its curve; within 15 cents once it settles.
    for (int k = 4; static_cast<double>(k) * m.hop < 0.38 * kRate; ++k) {
        const double t = static_cast<double>(k) * m.hop / kRate;
        const auto cell = static_cast<std::size_t>(seg.firstFrame + k) * static_cast<std::size_t>(m.slots);
        CAPTURE(t);
        const double bound = t < 0.064 ? 100.0 : t < 0.12 ? 45.0 : 15.0;
        CHECK(std::abs(cents(m.hz[cell], 50.0 + 100.0 * std::exp(-t / 0.03))) <= bound);
        CHECK(std::abs(toDb(m.amp[cell]) - toDb(0.9 * std::exp(-t / 0.15))) <= 0.5);
    }
    Setup s;
    s.params.noise = 0.0f;
    s.stereo = false;
    const Take t = play({&m, v}, s, x.size());
    const std::size_t b0 = seconds(0.08), b1 = seconds(0.5);
    CHECK(std::abs(toDb(rms(t.left.data(), b0, b1)) - toDb(rms(x.data(), b0, b1))) <= 0.5);
}

TEST_CASE("A hat is noise, and a pitched tone has no noise to speak of", "[dsp][partial]") {
    {
        const auto x = hitFile(Hit::hat, kRate);
        const PartialModel m = analyse(monoView(x, kRate));
        double partials = 0.0, noise = 0.0;
        for (std::size_t i = 0; i < m.amp.size(); ++i)
            partials += 0.5 * static_cast<double>(m.amp[i]) * m.amp[i];
        for (const float p : m.noise)
            noise += p;
        CHECK(partials <= 0.05 * noise);
    }
    {
        const auto x = harmonicTone(220.0, kRate, 1.0, 6);
        const PartialModel m = analyse(monoView(x, kRate));
        const auto frame = static_cast<std::size_t>(m.frameCount() / 2);
        double partials = 0.0, noise = 0.0;
        for (std::size_t s = 0; s < static_cast<std::size_t>(m.slots); ++s)
            partials += 0.5 * static_cast<double>(m.amp[frame * static_cast<std::size_t>(m.slots) + s]) *
                        m.amp[frame * static_cast<std::size_t>(m.slots) + s];
        for (std::size_t b = 0; b < PartialModel::kBands; ++b)
            noise += m.noise[frame * PartialModel::kBands + b];
        CHECK(toDb(std::sqrt(noise / partials)) <= -40.0);
        CHECK(m.fundamentalHz > 0.0f);
        CHECK(std::abs(cents(m.fundamentalHz, 220.0)) <= 5.0);
    }
}

TEST_CASE("A low tone's close partials are parted without being told its pitch", "[dsp][partial]") {
    for (const double f0 : {55.0, 70.0, 110.0}) {
        CAPTURE(f0);
        const auto x = harmonicTone(f0, kRate, 1.5, 200);
        const PartialModel m = analyse(monoView(x, kRate)); // pitchHz 0: the analysis measures the spacing
        const auto frame = static_cast<std::size_t>(m.frameCount() / 2);
        int parted = 0;
        for (int s = 0; s < m.slots; ++s) {
            const float hz = m.hz[frame * static_cast<std::size_t>(m.slots) + static_cast<std::size_t>(s)];
            const double k = std::round(hz / f0);
            parted += hz > 0.0f && k >= 1.0 && std::abs(cents(hz, k * f0)) <= 2.0 ? 1 : 0;
        }
        const int expected = std::min(kPartialLimit, static_cast<int>(std::min(200.0, 0.45 * kRate / f0)));
        CHECK(parted >= expected - 2);
        CHECK(std::abs(cents(m.fundamentalHz, f0)) <= 2.0);
    }
}

// A bass as a player would load one: a band-limited saw at f0, or two saws detuned apart by `detuneCents` (a Reese).
std::vector<float> lowBass(double f0, double detuneCents, double length) {
    std::vector<float> x(seconds(length));
    const int saws = detuneCents > 0.0 ? 2 : 1;
    for (int s = 0; s < saws; ++s) {
        const double hz = saws == 1 ? f0 : f0 * std::exp2((s == 0 ? -0.5 : 0.5) * detuneCents / 1200.0);
        for (std::size_t i = 0; i < x.size(); ++i) {
            double v = 0.0;
            const double t = kTau * hz * static_cast<double>(i) / kRate + s * 1.3;
            for (int k = 1; hz * k < 0.45 * kRate; ++k)
                v += std::sin(k * t) / k;
            x[i] += static_cast<float>(0.25 / saws * v);
        }
    }
    return x;
}

// Two signals' power in each third of an octave from 31.5 Hz to `topHz` over [from, to): Welch, Hann frames of
// 16384 (2.9 Hz bins) every 4096. Only the bands within 30 dB of the first signal's loudest are kept, as a band
// holding no harmonic of a low saw holds only its neighbours' leakage.
struct Bands {
    std::vector<double> a, b;
};
Bands thirdOctaves(const std::vector<float>& a, const std::vector<float>& b, std::size_t from, std::size_t to,
                   double topHz) {
    constexpr int kN = 16384;
    static RealFft<kN> fft;
    fft.prepare(kN);
    std::vector<float> wa(kN), wb(kN), reA(kN), imA(kN), reB(kN), imB(kN), sRe(kN), sIm(kN);
    std::vector<double> pa(kN / 2 + 1), pb(kN / 2 + 1);
    for (std::size_t at = from; at + kN <= to; at += kN / 4) {
        for (int i = 0; i < kN; ++i) {
            const auto w = static_cast<float>(0.5 - 0.5 * std::cos(kTau * (i + 0.5) / kN));
            wa[static_cast<std::size_t>(i)] = w * a[at + static_cast<std::size_t>(i)];
            wb[static_cast<std::size_t>(i)] = w * b[at + static_cast<std::size_t>(i)];
        }
        fft.forwardStereo(wa.data(), wb.data(), reA.data(), imA.data(), reB.data(), imB.data(), sRe.data(), sIm.data());
        for (std::size_t k = 0; k <= kN / 2; ++k) {
            pa[k] += static_cast<double>(reA[k]) * reA[k] + static_cast<double>(imA[k]) * imA[k];
            pb[k] += static_cast<double>(reB[k]) * reB[k] + static_cast<double>(imB[k]) * imB[k];
        }
    }
    Bands all;
    for (double centre = 31.5; centre * std::exp2(1.0 / 6.0) <= topHz; centre *= std::exp2(1.0 / 3.0)) {
        double sa = 1.0e-30, sb = 1.0e-30;
        for (std::size_t k = 0; k <= kN / 2; ++k) {
            const double hz = static_cast<double>(k) * kRate / kN;
            if (hz >= centre * std::exp2(-1.0 / 6.0) && hz < centre * std::exp2(1.0 / 6.0)) {
                sa += pa[k];
                sb += pb[k];
            }
        }
        all.a.push_back(10.0 * std::log10(sa));
        all.b.push_back(10.0 * std::log10(sb));
    }
    const double loudest = *std::max_element(all.a.begin(), all.a.end());
    Bands kept;
    for (std::size_t i = 0; i < all.a.size(); ++i)
        if (all.a[i] >= loudest - 30.0) {
            kept.a.push_back(all.a[i]);
            kept.b.push_back(all.b[i]);
        }
    return kept;
}

// A held wave below 50 Hz has a period longer than the onset finder's quiet time: a segment a cycle would leave no
// window long enough to part its partials.
TEST_CASE("A 30 and a 40 Hz saw analyse to their harmonics and play back their spectrum", "[dsp][partial]") {
    for (const double f0 : {30.0, 40.0}) {
        CAPTURE(f0);
        const auto x = lowBass(f0, 0.0, 1.5);
        const SampleView v = monoView(x, kRate);
        const PartialModel m = analyse(v);
        CHECK(m.segments.size() <= 2); // the file's start at most: no segment a cycle
        CHECK(std::abs(cents(m.fundamentalHz, f0)) <= 4.0);
        // Over the middle fifth every one of the first 40 harmonics sounds, within 4 cents (a 171 ms window's
        // sidelobes of the louder harmonic below pull the lowest few flat) and 0.5 dB.
        for (int frame = m.frameCount() * 2 / 5; frame < m.frameCount() * 3 / 5; ++frame) {
            for (int k = 1; k <= 40; ++k) {
                double nearest = 1.0e9, level = 0.0;
                for (int s = 0; s < m.slots; ++s) {
                    const auto cell = static_cast<std::size_t>(frame) * static_cast<std::size_t>(m.slots) +
                                      static_cast<std::size_t>(s);
                    if (m.hz[cell] > 0.0f && m.amp[cell] > 0.0f && std::abs(cents(m.hz[cell], k * f0)) < nearest) {
                        nearest = std::abs(cents(m.hz[cell], k * f0));
                        level = m.amp[cell];
                    }
                }
                CAPTURE(frame, k);
                CHECK(nearest <= 4.0);
                CHECK(std::abs(toDb(level / (0.25 / k))) <= 0.5);
            }
        }
        // Played back at Speed 1 and Tune 0 with every partial, each third of an octave holds the file's power
        // within 0.5 dB, up to where 256 partials reach.
        Setup s;
        s.stereo = false;
        s.params.partials = static_cast<float>(kPartialLimit);
        const Take t = play({&m, v}, s, x.size());
        const Bands bands = thirdOctaves(x, t.left, seconds(0.2), seconds(1.5), 0.6 * kPartialLimit * f0);
        REQUIRE(bands.a.size() >= 10);
        for (std::size_t b = 0; b < bands.a.size(); ++b) {
            CAPTURE(b, bands.a[b], bands.b[b]);
            CHECK(std::abs(bands.b[b] - bands.a[b]) <= 0.5);
        }
    }
}

TEST_CASE("An E1 Reese analyses to its beating harmonics and plays back its spectrum", "[dsp][partial]") {
    constexpr double f0 = 41.2034, detune = 16.0;
    const double lo = f0 * std::exp2(-0.5 * detune / 1200.0), hi = f0 * std::exp2(0.5 * detune / 1200.0);
    const auto x = lowBass(f0, detune, 1.5);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    CHECK(m.segments.size() <= 2);
    CHECK(std::abs(cents(m.fundamentalHz, f0)) <= 4.0);
    // A pair under 9.2 Hz apart (harmonics 2 to 24) is one partial at its middle whose level beats: wherever its beat
    // is open (the envelope at least 0.7) it sounds, within 8 cents and 2 dB of the beat.
    for (int frame = 0; frame < m.frameCount(); ++frame) {
        const double t = static_cast<double>(frame) * m.hop / kRate;
        if (t < 0.2 || t > 1.3)
            continue;
        for (int k = 2; k <= 24; ++k) {
            const double beat = std::abs(std::cos(3.14159265358979 * k * (hi - lo) * t + 0.65 * k));
            if (beat < 0.7)
                continue;
            double nearest = 1.0e9, level = 0.0;
            for (int s = 0; s < m.slots; ++s) {
                const auto cell =
                    static_cast<std::size_t>(frame) * static_cast<std::size_t>(m.slots) + static_cast<std::size_t>(s);
                if (m.hz[cell] > 0.0f && m.amp[cell] > 0.0f &&
                    std::abs(cents(m.hz[cell], k * 0.5 * (lo + hi))) < nearest) {
                    nearest = std::abs(cents(m.hz[cell], k * 0.5 * (lo + hi)));
                    level = m.amp[cell];
                }
            }
            CAPTURE(t, k, beat);
            CHECK(nearest <= 8.0);
            CHECK(std::abs(toDb(level / (0.25 / k * beat))) <= 2.0);
        }
    }
    // Pairs 10 to 26 Hz apart (harmonics 27 to 78, 1.1 to 3.2 kHz) are neither one partial nor two at 171 ms: they
    // play as band noise at their level. So the spectrum holds within 2 dB in each third of an octave to 5 kHz.
    Setup s;
    s.stereo = false;
    s.params.partials = static_cast<float>(kPartialLimit);
    const Take t = play({&m, v}, s, x.size());
    const Bands bands = thirdOctaves(x, t.left, seconds(0.2), seconds(1.5), 5000.0);
    REQUIRE(bands.a.size() >= 10);
    for (std::size_t b = 0; b < bands.a.size(); ++b) {
        CAPTURE(b, bands.a[b], bands.b[b]);
        CHECK(std::abs(bands.b[b] - bands.a[b]) <= 2.0);
    }
}

TEST_CASE("A harmonic tone plays back at its frequencies and levels", "[dsp][partial]") {
    const auto x = harmonicTone(220.0, kRate, 1.0, 6);
    const PartialModel m = analyse(monoView(x, kRate));
    Setup s;
    s.stereo = false;
    const Take t = play({&m, monoView(x, kRate)}, s, x.size());
    const std::size_t from = seconds(0.2), to = seconds(0.8);
    for (int k = 1; k <= 6; ++k) {
        CAPTURE(k);
        CHECK(std::abs(cents(toneHz(t.left, from, to, kRate, 220.0 * k), 220.0 * k)) <= 0.5);
        CHECK(std::abs(toneDb(t.left, from, to, 220.0 * k, kRate, 0.3 / k)) <= 0.2);
    }
}

TEST_CASE("Pitch holds whatever the step, stopped included", "[dsp][partial]") {
    const auto x = harmonicTone(220.0, kRate, 2.0, 4);
    const PartialModel m = analyse(monoView(x, kRate));
    for (const double step : {0.25, 0.5, 1.0, 2.0, 4.0, 0.0, -0.0, -1.0}) {
        CAPTURE(step);
        Setup s;
        s.position = step < 0.0 || std::signbit(step) ? 1.6 * kRate : 0.1 * kRate;
        s.step = step;
        s.stereo = false;
        const Take t = play({&m, monoView(x, kRate)}, s, seconds(0.35));
        CHECK(std::abs(cents(toneHz(t.left, seconds(0.05), seconds(0.35), kRate, 220.0), 220.0)) <= 1.0);
        CHECK(std::abs(toneDb(t.left, seconds(0.05), seconds(0.35), 220.0, kRate, 0.3)) <= 0.5);
    }
}

TEST_CASE("Wobble 0 holds each partial steady; 1 keeps its movement", "[dsp][partial]") {
    const auto x = harmonicTone(330.0, kRate, 1.5, 3, 40.0, 5.0);
    const PartialModel m = analyse(monoView(x, kRate));
    const auto spread = [&](float wobble) {
        Setup s;
        s.params.wobble = wobble;
        s.params.partials = 1.0f;
        s.params.noise = 0.0f;
        s.stereo = false;
        const Take t = play({&m, monoView(x, kRate)}, s, x.size());
        const auto f = periodHz(t.left, seconds(0.2), seconds(1.3), kRate);
        double lo = 1e9, hi = 0.0;
        for (const double v : f) {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        return cents(hi, lo);
    };
    CHECK(spread(1.0f) >= 70.0);
    CHECK(spread(0.0f) <= 2.0);
    CHECK(std::abs(spread(0.5f) - 0.5 * spread(1.0f)) <= 6.0);
}

TEST_CASE("Inharmonic and Shift move each partial as the law says, and the picture shows what plays",
          "[dsp][partial]") {
    const auto x = harmonicTone(220.0, kRate, 1.0, 4);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    const PartialView pv{&m, v};
    for (const float inharmonic : {-0.6f, 0.0f, 0.5f}) {
        for (const float shift : {0.0f, 150.0f, -90.0f}) {
            CAPTURE(inharmonic, shift);
            Setup s;
            s.params.inharmonic = inharmonic;
            s.params.shift = shift;
            s.params.noise = 0.0f;
            s.stereo = false;
            const Take t = play(pv, s, x.size());
            std::array<PartialPoint, kPartialLimit> points{};
            const int n = partialPicture(pv, 0.5 * kRate, s.params, 1.0, kRate, points.data(), kPartialLimit);
            REQUIRE(n >= 4);
            for (int k = 1; k <= 4; ++k) {
                const double expected =
                    m.referenceHz * std::pow(220.0 * k / m.referenceHz, std::pow(1.5, inharmonic)) + shift;
                const auto drawn = std::find_if(points.begin(), points.begin() + n, [&](const PartialPoint& p) {
                    return std::abs(cents(p.hz, expected)) < 20.0;
                });
                CAPTURE(k, expected);
                REQUIRE(drawn != points.begin() + n);
                CHECK(std::abs(cents(drawn->hz, expected)) <= 1.0);
                CHECK(std::abs(cents(toneHz(t.left, seconds(0.2), seconds(0.8), kRate, expected), expected)) <= 1.0);
                CHECK(std::abs(toneDb(t.left, seconds(0.2), seconds(0.8), expected, kRate, drawn->levelL)) <= 0.3);
            }
        }
    }
}

TEST_CASE("Odd/Even and Partials take levels as the law says", "[dsp][partial]") {
    const auto x = harmonicTone(220.0, kRate, 1.0, 6);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    const PartialView pv{&m, v};
    const auto level = [&](const PartialParams& p, int k) {
        Setup s;
        s.params = p;
        s.params.noise = 0.0f;
        s.stereo = false;
        const Take t = play(pv, s, x.size());
        return toneDb(t.left, seconds(0.2), seconds(0.8), 220.0 * k, kRate, 0.3 / k);
    };
    PartialParams odd = rowDefaults();
    odd.oddEven = 0.75f; // odd harmonics above the first fall to 1 - 0.75
    CHECK(std::abs(level(odd, 1)) <= 0.2);
    CHECK(std::abs(level(odd, 3) - toDb(0.25)) <= 0.3);
    CHECK(std::abs(level(odd, 2)) <= 0.2);
    PartialParams even = rowDefaults();
    even.oddEven = -1.0f;
    CHECK(level(even, 2) <= -60.0);
    CHECK(std::abs(level(even, 3)) <= 0.2);
    PartialParams few = rowDefaults();
    few.partials = 2.5f; // the strongest two whole, the third at half
    CHECK(std::abs(level(few, 1)) <= 0.2);
    CHECK(std::abs(level(few, 3) - toDb(0.5)) <= 0.3);
    CHECK(level(few, 5) <= -60.0);
}

TEST_CASE("Formant moves the spectrum's shape, not its partials", "[dsp][partial]") {
    const auto x = harmonicTone(110.0, kRate, 1.0, 24);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    const PartialView pv{&m, v};
    std::array<PartialPoint, kPartialLimit> flat{}, up{};
    PartialParams p = rowDefaults();
    const int n0 = partialPicture(pv, 0.5 * kRate, p, 1.0, kRate, flat.data(), kPartialLimit);
    p.formant = 12.0f;
    const int n1 = partialPicture(pv, 0.5 * kRate, p, 1.0, kRate, up.data(), kPartialLimit);
    REQUIRE(n0 == n1);
    double lowSide = 0.0, highSide = 0.0;
    for (int i = 0; i < n0; ++i) {
        CHECK(flat[static_cast<std::size_t>(i)].hz == up[static_cast<std::size_t>(i)].hz);
        const double gain = toDb(up[static_cast<std::size_t>(i)].levelL / flat[static_cast<std::size_t>(i)].levelL);
        CHECK(std::abs(gain) <= kFormantLimitDb + 0.01);
        (flat[static_cast<std::size_t>(i)].hz < 1000.0f ? lowSide : highSide) += gain;
    }
    // The tone falls 6 dB an octave: an octave up, the shape a high harmonic takes is a lower one's, louder.
    CHECK(highSide > lowSide);
}

TEST_CASE("Formant keeps a tone's level over the noise floor it was recorded with", "[dsp][partial]") {
    for (const double f0 : {55.0, 110.0, 196.0, 523.0}) {
        auto x = harmonicTone(f0, kRate, 1.0, static_cast<int>(20000.0 / f0));
        std::minstd_rand random(5);
        std::normal_distribution<float> floor(0.0f, std::pow(10.0f, -72.0f / 20.0f));
        for (auto& s : x)
            s += floor(random);
        const SampleView v = monoView(x, kRate);
        const PartialModel m = analyse(v);
        const auto level = [&](float semitones) {
            Setup s;
            s.position = 0.25 * kRate;
            s.params.formant = semitones;
            s.stereo = false;
            const Take t = play({&m, v}, s, seconds(0.6));
            double power = 0.0;
            for (std::size_t i = seconds(0.2); i < t.left.size(); ++i)
                power += static_cast<double>(t.left[i]) * t.left[i];
            return 0.5 * toDb(power);
        };
        const double rest = level(0.0f);
        for (const float semitones : {-5.0f, -2.0f, 2.0f, 5.0f}) {
            const double change = level(semitones) - rest;
            CAPTURE(f0, semitones, change);
            CHECK(std::abs(change) <= 4.0);
        }
    }
}

TEST_CASE("A head jump glides without a click", "[dsp][partial]") {
    std::vector<float> x = harmonicTone(220.0, kRate, 1.0, 5);
    const auto b = harmonicTone(330.0, kRate, 1.0, 5);
    x.insert(x.end(), b.begin(), b.end());
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    Setup s;
    s.position = 0.3 * kRate;
    s.stereo = false;
    const std::size_t jumpAt = seconds(0.2);
    const Take t = play({&m, v}, s, seconds(0.4), [&](Call& c) {
        if (c.done == jumpAt)
            c.head.position = 1.5 * kRate;
    });
    const double steady =
        std::max(bend(t.left, seconds(0.05), seconds(0.18)), bend(t.left, seconds(0.25), seconds(0.38)));
    CHECK(bend(t.left, jumpAt - seconds(0.005), jumpAt + seconds(0.01)) <= 1.2 * steady);
    CHECK(std::abs(toneDb(t.left, seconds(0.25), seconds(0.38), 330.0, kRate, 0.3)) <= 0.5);
}

TEST_CASE("A jump into an attack plays the attack from there", "[dsp][partial]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    const PartialModel m = analyse(v);
    Setup s;
    s.position = 0.15 * kRate;
    const std::size_t jumpAt = seconds(0.1);
    const double landing = static_cast<double>(loopOnsets()[2]) + 0.004 * kRate; // 4 ms into the snare
    const Take t = play({&m, v}, s, seconds(0.2), [&](Call& c) {
        if (c.done == jumpAt)
            c.head.position = landing;
    });
    // Past the 1.5 ms entry and until the attack's fade, the output is the file there.
    double most = 0.0;
    for (std::size_t i = jumpAt + seconds(0.002); i < jumpAt + seconds(0.010); ++i) {
        const auto at = static_cast<std::size_t>(landing) + (i - jumpAt);
        most = std::max(most, static_cast<double>(std::abs(t.left[i] - loop.left[at])));
    }
    CHECK(most <= 1.0e-3);
}

TEST_CASE("Parameters swept every block stay finite and bounded", "[dsp][partial]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    const PartialModel m = analyse(v);
    std::mt19937 random(11);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    Setup s;
    s.block = 64;
    const Take t = play({&m, v}, s, seconds(2.0), [&](Call& c) {
        PartialParams& p = c.setup.params;
        p.partials = 1.0f + 255.0f * unit(random);
        p.wobble = unit(random);
        p.oddEven = 2.0f * unit(random) - 1.0f;
        p.inharmonic = 2.0f * unit(random) - 1.0f;
        p.shift = 2000.0f * unit(random) - 1000.0f;
        p.noise = 2.0f * unit(random);
        p.formant = 48.0f * unit(random) - 24.0f;
        c.setup.pitch = std::exp2(4.0f * unit(random) - 2.0f);
    });
    double most = 0.0;
    for (std::size_t i = 0; i < t.left.size(); ++i) {
        REQUIRE(std::isfinite(t.left[i]));
        REQUIRE(std::isfinite(t.right[i]));
        most = std::max({most, static_cast<double>(std::abs(t.left[i])), static_cast<double>(std::abs(t.right[i]))});
    }
    CHECK(most <= 16.0);
}

TEST_CASE("At its rows' defaults the bank plays the file at its level", "[dsp][partial]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    const PartialModel m = analyse(v);
    const Take t = play({&m, v}, Setup{}, loop.left.size());
    CHECK(std::abs(toDb(rms(t.left.data(), 0, t.left.size())) - toDb(rms(loop.left.data(), 0, loop.left.size()))) <=
          1.0);
    CHECK(std::abs(toDb(rms(t.right.data(), 0, t.right.size())) - toDb(rms(loop.right.data(), 0, loop.right.size()))) <=
          1.0);
}

TEST_CASE("The analysis is deterministic and can be cancelled", "[dsp][partial]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    PartialModel a, b;
    REQUIRE(analysePartials(v, a) == PartialAnalysis::done);
    REQUIRE(analysePartials(v, b) == PartialAnalysis::done);
    CHECK(a == b);
    CHECK(a.frameCount() > 0);
    for (const int after : {0, 1, 10, 200}) {
        CAPTURE(after);
        int asked = 0;
        PartialModel c = a;
        CHECK(analysePartials(v, c, [&] { return asked++ >= after; }) == PartialAnalysis::cancelled);
        CHECK(c == PartialModel{});
    }
    PartialModel e;
    CHECK(analysePartials(SampleView{}, e) == PartialAnalysis::empty);
}

TEST_CASE("Calls of one frame play what calls of 32 do", "[dsp][partial]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    const PartialModel m = analyse(v);
    Setup one, many;
    one.block = 1;
    many.block = 32;
    const Take a = play({&m, v}, one, seconds(1.0));
    const Take b = play({&m, v}, many, seconds(1.0));
    double most = 0.0;
    for (std::size_t i = 0; i < a.left.size(); ++i)
        most = std::max({most, static_cast<double>(std::abs(a.left[i] - b.left[i])),
                         static_cast<double>(std::abs(a.right[i] - b.right[i]))});
    CHECK(most <= 1.0e-4);
}

TEST_CASE("A reverse read plays each hit's attack backward and nothing before it", "[dsp][partial]") {
    const auto x = hitFile(Hit::snare, kRate);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    const auto onset = static_cast<double>(m.onsets[0]);
    Setup s;
    s.position = onset + 0.2 * kRate;
    s.step = -1.0;
    s.stereo = false;
    const Take t = play({&m, v}, s, seconds(0.25));
    // Reaching the onset from 25 ms above it, the output becomes the file read backward.
    const std::size_t atOnset = seconds(0.2);
    double most = 0.0;
    for (std::size_t i = atOnset - seconds(0.012); i < atOnset; ++i)
        most = std::max(most, static_cast<double>(std::abs(t.left[i] - x[static_cast<std::size_t>(s.position) - i])));
    CHECK(most <= 1.0e-3);
    CHECK(peak(t.left, atOnset + seconds(0.003), t.left.size()) <= 1.0e-3);
    const std::size_t b0 = seconds(0.02), b1 = seconds(0.15);
    CHECK(std::abs(toDb(rms(t.left.data(), b0, b1)) - toDb(rms(x.data(), static_cast<std::size_t>(onset + 0.05 * kRate),
                                                               static_cast<std::size_t>(onset + 0.18 * kRate)))) <=
          1.5);
}

TEST_CASE("A held head sustains, forward or reverse", "[dsp][partial]") {
    const auto x = hitFile(Hit::kick, kRate);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    for (const double step : {0.0, -0.0}) {
        CAPTURE(std::signbit(step));
        Setup s;
        s.position = 0.2 * kRate;
        s.step = step;
        s.stereo = false;
        const Take t = play({&m, v}, s, seconds(1.05));
        const double level = toDb(rms(t.left.data(), seconds(0.05), seconds(1.05)));
        CHECK(level >= -30.0);
        for (std::size_t a = seconds(0.05); a + seconds(0.1) <= t.left.size(); a += seconds(0.1))
            CHECK(std::abs(toDb(rms(t.left.data(), a, a + seconds(0.1))) - level) <= 0.5);
        // The start is the file read in the head's direction.
        const double dir = std::signbit(step) ? -1.0 : 1.0;
        double most = 0.0;
        for (std::size_t i = 0; i < seconds(0.012); ++i)
            most = std::max(most,
                            static_cast<double>(std::abs(
                                t.left[i] - x[static_cast<std::size_t>(s.position + dir * static_cast<double>(i))])));
        CHECK(most <= 1.0e-3);
    }
}

TEST_CASE("A model at another rate plays at its own pitch", "[dsp][partial]") {
    constexpr double fileRate = 44100.0;
    const auto x = sine(440.0, fileRate, 1.0, 0.5);
    const SampleView v = monoView(x, fileRate);
    const PartialModel m = analyse(v);
    Setup s;
    s.step = fileRate / kRate;
    s.stereo = false;
    const Take t = play({&m, v}, s, seconds(0.9));
    CHECK(std::abs(cents(toneHz(t.left, seconds(0.1), seconds(0.85), kRate, 440.0), 440.0)) <= 0.5);
    CHECK(std::abs(toneDb(t.left, seconds(0.1), seconds(0.85), 440.0, kRate, 0.5)) <= 0.2);
}

TEST_CASE("An end moved under the attack is never read past and does not click", "[dsp][partial]") {
    std::vector<float> x = hitFile(Hit::snare, kRate);
    const SampleView clean = monoView(x, kRate);
    const PartialModel m = analyse(clean);
    const auto onset = static_cast<std::size_t>(m.onsets[0]);
    Setup s;
    s.position = static_cast<double>(onset);
    s.stereo = false;
    const std::size_t cutAt = seconds(0.006);
    double stepMost = 0.0;
    for (std::size_t i = onset + 1; i < onset + seconds(0.02); ++i)
        stepMost = std::max(stepMost, static_cast<double>(std::abs(x[i] - x[i - 1])));
    const Take t = play({&m, clean}, s, seconds(0.05), [&](Call& c) {
        if (c.done == cutAt) {
            const auto end = static_cast<std::size_t>(c.head.position) + 2;
            for (std::size_t i = end; i < x.size(); ++i)
                x[i] = 100.0f; // not the file any more: never to be heard
            c.view.file.frames = end;
        }
    });
    CHECK(peak(t.left, 0, t.left.size()) <= 1.0);
    double jump = 0.0;
    for (std::size_t i = 1; i < t.left.size(); ++i)
        jump = std::max(jump, static_cast<double>(std::abs(t.left[i] - t.left[i - 1])));
    CHECK(jump <= stepMost + 0.02);
    CHECK(peak(t.left, cutAt + seconds(0.004), t.left.size()) <= 1.0e-4);
}

TEST_CASE("A reverse read never uses a frame below the first, nor after the first rises", "[dsp][partial]") {
    const Loop loop = hitLoop(kRate);
    std::vector<float> x = loop.left;
    const std::size_t first = loopOnsets()[2] + seconds(0.1);
    for (std::size_t i = 0; i < first; ++i)
        x[i] = static_cast<float>(50.0 * std::sin(kTau * 1000.0 * static_cast<double>(i) / kRate));
    SampleView v = monoView(x, kRate);
    v.first = first;
    const PartialModel m = analyse(v); // the loud tone below `first` is in the model: never to be heard
    {
        Setup s;
        s.position = static_cast<double>(first) + 0.1 * kRate;
        s.step = -1.0;
        s.stereo = false;
        const Take t = play({&m, v}, s, seconds(0.3));
        CHECK(peak(t.left, 0, t.left.size()) <= 1.0);
        CHECK(peak(t.left, seconds(0.1) + seconds(0.003), t.left.size()) <= 1.0e-4);
    }
    {
        // First rising past the head: the head is then below it, with the loud part still ahead.
        std::vector<float> y = loop.left;
        const std::size_t loud = loopOnsets()[3];
        for (std::size_t i = loud; i < y.size(); ++i)
            y[i] = static_cast<float>(50.0 * std::sin(kTau * 1000.0 * static_cast<double>(i) / kRate));
        const SampleView w = monoView(y, kRate);
        const PartialModel n = analyse(w);
        Setup s;
        s.position = 0.1 * kRate;
        s.stereo = false;
        const std::size_t raiseAt = seconds(0.4);
        const Take t = play({&n, w}, s, seconds(1.0), [&](Call& c) {
            if (c.done == raiseAt)
                c.view.file.first = static_cast<std::size_t>(1.5 * kRate);
        });
        CHECK(peak(t.left, 0, t.left.size()) <= 1.0);
        CHECK(peak(t.left, raiseAt + seconds(0.003), t.left.size()) <= 1.0e-4);
    }
}

TEST_CASE("A vibrato played through the pitch has no steps, however long the calls", "[dsp][partial]") {
    const auto x = sine(1000.0, kRate, 1.0, 0.5);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    for (const int block : {32, 512}) {
        CAPTURE(block);
        Setup s;
        s.position = 0.5 * kRate;
        s.step = 0.0;
        s.block = block;
        s.stereo = false;
        const Take t = play({&m, v}, s, seconds(1.0), [&](Call& c) {
            c.setup.pitch = std::exp2(50.0 / 1200.0 * std::sin(kTau * 6.0 * static_cast<double>(c.done) / kRate));
        });
        const auto f = periodHz(t.left, seconds(0.1), seconds(0.95), kRate);
        double lo = 1e9, hi = 0.0, stepMost = 0.0;
        for (std::size_t i = 0; i < f.size(); ++i) {
            lo = std::min(lo, f[i]);
            hi = std::max(hi, f[i]);
            if (i > 0)
                stepMost = std::max(stepMost, std::abs(cents(f[i], f[i - 1])));
        }
        CHECK(cents(hi, lo) >= 90.0);
        CHECK(stepMost <= 3.0);
    }
}

TEST_CASE("The output rate may change from call to call", "[dsp][partial]") {
    const auto x = harmonicTone(220.0, kRate, 2.0, 3);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    Setup s;
    s.position = 0.1 * kRate;
    s.stereo = false;
    const std::array<double, 3> rates{44100.0, 48000.0, 96000.0};
    const Take t = play({&m, v}, s, seconds(1.0), [&](Call& c) {
        c.setup.rate = rates[static_cast<std::size_t>(c.index) % rates.size()];
        c.setup.step = kRate / c.setup.rate;
    });
    const double level = toDb(rms(t.left.data(), seconds(0.1), seconds(1.0)));
    CHECK(std::abs(level - toDb(rms(x.data(), seconds(0.2), seconds(1.0)))) <= 1.0);
    for (std::size_t i = 0; i < t.left.size(); ++i)
        REQUIRE(std::isfinite(t.left[i]));
    CHECK(peak(t.left, 0, t.left.size()) <= 1.0);
}

TEST_CASE("One channel out is the middle of two, and a seed plays the same noise again", "[dsp][partial]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    const PartialModel m = analyse(v);
    Setup s;
    s.params.noise = 0.0f;
    const Take both = play({&m, v}, s, seconds(1.0));
    s.stereo = false;
    const Take middle = play({&m, v}, s, seconds(1.0));
    double most = 0.0;
    for (std::size_t i = 0; i < middle.left.size(); ++i)
        most = std::max(most, static_cast<double>(std::abs(middle.left[i] - 0.5f * (both.left[i] + both.right[i]))));
    CHECK(most <= 1.0e-5);

    Setup n;
    const Take a = play({&m, v}, n, seconds(1.0));
    const Take b = play({&m, v}, n, seconds(1.0));
    CHECK(a.left == b.left);
    CHECK(a.right == b.right);
    n.seed = 8;
    const Take c = play({&m, v}, n, seconds(1.0));
    CHECK(c.left != a.left);
}

TEST_CASE("A start between two hits begins as the file and crosses into the bank", "[dsp][partial]") {
    const Loop loop = hitLoop(kRate);
    const SampleView v = stereoView(loop.left, loop.right, kRate);
    const PartialModel m = analyse(v);
    Setup s;
    s.position = 0.2 * kRate; // the first kick's body, between it and the hat
    const Take t = play({&m, v}, s, seconds(0.1));
    const auto at = static_cast<std::size_t>(s.position);
    double most = 0.0;
    for (std::size_t i = 0; i < seconds(0.015); ++i)
        most = std::max(most, static_cast<double>(std::abs(t.left[i] - loop.left[at + i])));
    CHECK(most <= 1.0e-3);
    // A step of -60 dB would show here; the 2 ms crossing into the bank does not.
    CHECK(bend(t.left, seconds(0.001), seconds(0.03)) <= 1.0e-3);
    CHECK(std::abs(toDb(rms(t.left.data(), seconds(0.025), seconds(0.1))) -
                   toDb(rms(loop.left.data(), at + seconds(0.025), at + seconds(0.1)))) <= 1.0);
}

TEST_CASE("A loop shorter than a hop holds the sound at its centre", "[dsp][partial]") {
    const auto x = hitFile(Hit::kick, kRate);
    SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    v.loopA = 0.2 * kRate;
    v.loopB = v.loopA + 100.0;
    v.wrap = LoopWrap::loop;
    const LoopSpan span = loopSpan(v);
    Setup s;
    s.position = v.loopA;
    s.stereo = false;
    const Take t =
        play({&m, v}, s, seconds(0.5), [&](Call& c) { c.head.position = foldIntoLoop(span, c.head.position); });
    const double level = toDb(rms(t.left.data(), seconds(0.05), seconds(0.5)));
    CHECK(level >= -30.0);
    for (std::size_t a = seconds(0.05); a + seconds(0.05) <= t.left.size(); a += seconds(0.05))
        CHECK(std::abs(toDb(rms(t.left.data(), a, a + seconds(0.05))) - level) <= 0.5);
}

TEST_CASE("A loop's wrap glides, and its reads keep inside the loop", "[dsp][partial]") {
    std::vector<float> x = harmonicTone(220.0, kRate, 1.0, 4);
    const auto b = harmonicTone(330.0, kRate, 1.0, 4);
    x.insert(x.end(), b.begin(), b.end());
    for (std::size_t i = seconds(1.6); i < x.size(); ++i)
        x[i] = static_cast<float>(50.0 * std::sin(kTau * 3000.0 * static_cast<double>(i) / kRate));
    SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong}) {
        CAPTURE(static_cast<int>(wrap));
        v.loopA = 0.6 * kRate;
        v.loopB = 1.4 * kRate;
        v.wrap = wrap;
        const LoopSpan span = loopSpan(v);
        Setup s;
        s.position = 0.7 * kRate;
        s.stereo = false;
        const Take t = play({&m, v}, s, seconds(2.0), [&](Call& c) {
            const double folded = foldIntoLoop(span, c.head.position);
            if (wrap == LoopWrap::pingPong) {
                const double length = span.length();
                const double phase = std::fmod(c.head.position - span.a, 2.0 * length);
                c.setup.step = phase < length ? 1.0 : -1.0;
                c.head.position = c.setup.step > 0.0 ? span.a + phase : span.a + 2.0 * length - phase;
            } else {
                c.head.position = folded;
            }
        });
        CHECK(peak(t.left, 0, t.left.size()) <= 1.0);
        for (std::size_t i = 0; i < t.left.size(); ++i)
            REQUIRE(std::isfinite(t.left[i]));
        CHECK(bend(t.left, seconds(0.05), t.left.size()) <= 0.2);
    }
}

TEST_CASE("A ping-pong loop's read turns where every engine's does, half a frame inside its ends", "[dsp][partial]") {
    // A tone and a ping-pong loop between frames, the head carried round it as a host carries it (reflected where it
    // turns, its step turned with it), in calls of 7 and 13. Each control (every controlPeriod samples from the start,
    // the tone never gliding) reads the model where foldIntoLoop puts the head at that sample, the fold the reader and
    // the other engines turn at (kPingPongTurn): the read turns with no corner and laps in twice the loop's length, as
    // theirs do. Crept through each turn at 0.005 frames a sample, the half frame beside it holds controls.
    const auto x = harmonicTone(220.0, kRate, 1.5, 4);
    SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    v.loopA = 0.5 * kRate + 0.37;
    v.loopB = v.loopA + 3000.3;
    v.wrap = LoopWrap::pingPong;
    const LoopSpan span = loopSpan(v);
    REQUIRE(span.length() > static_cast<double>(m.hop));
    const double from = span.a - kPingPongTurn, to = span.b - kPingPongTurn;
    struct Run {
        double position, step;
        std::size_t frames;
    };
    for (const Run run : {Run{to - 1.0, 0.005, 400}, Run{from + 1.0, -0.005, 400},
                          Run{span.a + 100.0, 1.0, seconds(0.4)}, Run{span.a + 100.0, -2.7, seconds(0.4)}})
        for (const int block : {7, 13}) {
            CAPTURE(run.position - span.a, run.step, block);
            PartialEngine e;
            e.prepare(kRate);
            double position = run.position, step = run.step;
            e.start({&m, v}, {position, step}, kRate, 7);
            std::vector<float> out(static_cast<std::size_t>(block));
            const auto period = static_cast<std::size_t>(partial::controlPeriod(kRate));
            double lo = to, hi = from, worst = 0.0;
            int reads = 0;
            for (std::size_t done = 0; done < run.frames; done += static_cast<std::size_t>(block)) {
                e.render({&m, v}, {position, step}, kRate, 1.0, rowDefaults(), out.data(), nullptr, block);
                const std::size_t at = (period - done % period) % period;
                if (at < static_cast<std::size_t>(block)) {
                    const double read = e.report().position;
                    const double head = position + step * static_cast<double>(at);
                    worst = std::max(worst, std::abs(foldIntoLoop(span, head) - read));
                    lo = std::min(lo, read);
                    hi = std::max(hi, read);
                    ++reads;
                }
                position += step * block;
                if (position > to) {
                    position = 2.0 * to - position;
                    step = -step;
                } else if (position < from) {
                    position = 2.0 * from - position;
                    step = -step;
                }
            }
            CAPTURE(reads, worst, to - hi, lo - from);
            CHECK(reads > 5);
            CHECK(worst < 1.0e-6);
            // The read reaches the turn it crept through, and in laps both, within a control's travel of each.
            const double reach = 32.0 * std::abs(run.step) + 1.0e-6;
            const bool laps = std::abs(run.step) >= 1.0;
            if (laps || run.step > 0.0)
                CHECK(to - hi <= reach);
            if (laps || run.step < 0.0)
                CHECK(lo - from <= reach);
        }
}

TEST_CASE("A tone played four times higher folds nothing back", "[dsp][partial]") {
    std::vector<float> x(seconds(1.0));
    for (std::size_t i = 0; i < x.size(); ++i) {
        double v = 0.0;
        for (int k = 1; k <= 4; ++k)
            v += 0.2 * std::sin(kTau * 2500.0 * k * static_cast<double>(i) / kRate);
        x[i] = static_cast<float>(v);
    }
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    Setup s;
    s.pitch = 4.0;
    s.stereo = false;
    const Take t = play({&m, v}, s, seconds(0.5));
    const std::size_t from = seconds(0.1), to = seconds(0.45);
    CHECK(std::abs(toneDb(t.left, from, to, 10000.0, kRate, 0.2)) <= 0.5);
    CHECK(std::abs(toneDb(t.left, from, to, 20000.0, kRate, 0.2)) <= 0.5);
    CHECK(toneDb(t.left, from, to, 18000.0, kRate, 0.2) <= -80.0); // 30 kHz folded
    CHECK(toneDb(t.left, from, to, 8000.0, kRate, 0.2) <= -80.0);  // 40 kHz folded
}

TEST_CASE("The report says what plays", "[dsp][partial]") {
    const auto x = hitFile(Hit::snare, kRate);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    PartialEngine e;
    e.prepare(kRate);
    SampleHead head{static_cast<double>(m.onsets[0]), 1.0};
    e.start({&m, v}, head, kRate, 1);
    std::vector<float> l(64);
    e.render({&m, v}, head, kRate, 1.0, rowDefaults(), l.data(), nullptr, 64);
    CHECK(e.report().attack == 1.0f);
    for (int i = 0; i < 100; ++i) {
        head.position += 64.0;
        e.render({&m, v}, head, kRate, 1.0, rowDefaults(), l.data(), nullptr, 64);
    }
    CHECK(e.report().attack == 0.0f);
    CHECK(e.report().sounding >= 1);
    CHECK(e.report().noise > 0.0f);
    CHECK(std::abs(e.report().position - head.position) <= 64.0);
    PartialView other{&m, v};
    other.file.rate = 44100.0; // not the file the model came from
    e.render(other, head, kRate, 1.0, rowDefaults(), l.data(), nullptr, 64);
    CHECK(peak(l, 0, l.size()) == 0.0);
}

namespace {

// The largest step between two samples of y.
double largestStep(const std::vector<float>& y) {
    double most = 0.0;
    for (std::size_t i = 1; i < y.size(); ++i)
        most = std::max(most, static_cast<double>(std::abs(y[i] - y[i - 1])));
    return most;
}

// A sine's own largest step between two samples.
double sineStep(double hz, double amplitude, double rate = kRate) { return kTau * hz / rate * amplitude; }

// The largest step the bank's fastest crossfade adds: 1.5 ms of raised cosine into an attack, between two sines of
// `amplitude` in any phase (pi / 2 x 2 amplitude / 72 samples at 48 kHz).
double entryStep(double amplitude) { return kTau / 4.0 * 2.0 * amplitude / (PartialEngine::kEntrySeconds * kRate); }

// A host's head over a loop that may move under it: wrapped into it, or turned at its ends for a ping-pong.
void keepInLoop(Call& c) {
    const LoopSpan span = loopSpan(c.view.file);
    if (!span.active())
        return;
    double& p = c.head.position;
    if (span.wrap == LoopWrap::loop) {
        p = foldIntoLoop(span, p);
    } else if (p >= span.b) {
        p = 2.0 * span.b - p;
        c.setup.step = -1.0;
    } else if (p < span.a) {
        p = 2.0 * span.a - p;
        c.setup.step = 1.0;
    }
}

} // namespace

TEST_CASE("A head stopped on an onset sustains once its attack has played", "[dsp][partial]") {
    // A 55 Hz sine stopped at frame 0, in the lead of its onset at frame 1, or on the onset, and a kick stopped on its
    // onset each hold the first frame after the attack's hold: the sine within 0.05 dB and 2 cents of itself, the
    // kick's partials within 0.25 dB of its file there, not its noise alone.
    const auto x = sine(55.0, kRate, 2.0, 0.25);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    REQUIRE(m.onsets.size() == 1);
    for (const double at : {0.0, static_cast<double>(m.onsets[0])})
        for (const double step : {0.0, -0.0}) {
            CAPTURE(at, std::signbit(step));
            Setup s;
            s.position = at;
            s.step = step;
            s.stereo = false;
            const Take t = play({&m, v}, s, seconds(1.05));
            CHECK(std::abs(toneDb(t.left, seconds(0.05), seconds(1.05), 55.0, kRate, 0.25)) <= 0.1);
            CHECK(std::abs(cents(toneHz(t.left, seconds(0.05), seconds(1.05), kRate, 55.0), 55.0)) <= 2.0);
            for (std::size_t a = seconds(0.05); a + seconds(0.1) <= t.left.size(); a += seconds(0.1))
                CHECK(std::abs(toDb(rms(t.left.data(), a, a + seconds(0.1))) - toDb(0.25 / std::sqrt(2.0))) <= 0.1);
        }
    const auto kick = hitFile(Hit::kick, kRate);
    const SampleView kv = monoView(kick, kRate);
    const PartialModel km = analyse(kv);
    const auto onset = static_cast<std::size_t>(km.onsets[0]);
    const double file = toDb(rms(kick.data(), onset + seconds(0.015), onset + seconds(0.025)));
    for (const double step : {0.0, -0.0}) {
        CAPTURE(std::signbit(step));
        Setup s;
        s.position = static_cast<double>(onset);
        s.step = step;
        s.params.noise = 0.0f; // the noise held is the noise of one frame, not steady over 100 ms
        s.stereo = false;
        const Take t = play({&km, kv}, s, seconds(1.05));
        for (std::size_t a = seconds(0.05); a + seconds(0.1) <= t.left.size(); a += seconds(0.1))
            CHECK(std::abs(toDb(rms(t.left.data(), a, a + seconds(0.1))) - file) <= 0.5);
    }
}

TEST_CASE("No attack reads a frame a move gave up once its crossing is over, while First, End and a loop between "
          "frames move",
          "[dsp][partial]") {
    const std::vector<float> x = sine(110.0, kRate, 3.0);
    const PartialModel m = analyse(monoView(x, kRate));
    for (const LoopWrap wrap : {LoopWrap::none, LoopWrap::loop, LoopWrap::pingPong})
        for (const double step : {0.67, -0.67})
            for (const double semitones : {0.0, 19.0}) {
                CAPTURE(wrap, step, semitones);
                int spoiled = 0;
                float loudest = 0.0f;
                CHECK(nonFiniteWhileMoving<PartialEngine>(
                          x, rowDefaults(), wrap, step, semitones,
                          [&](const SampleView& v) { return PartialView{&m, v}; }, spoiled, loudest) == 0);
                CHECK(spoiled > 10);
                CHECK(loudest > 0.1f);
            }
}

TEST_CASE("A bound or loop moved under the attack leaves its read where it was", "[dsp][partial]") {
    // The attack keeps the read it began with, so a loop's start, the first frame, or the loop's or the file's end
    // moved under it moves nothing: no read steps more than the sine's own 0.0018, and a wrap into the onset's lead
    // no more than the sine and the crossfade into the attack it plays.
    const auto x = sine(55.0, kRate, 2.0, 0.25);
    const SampleView clean = monoView(x, kRate);
    const PartialModel m = analyse(clean);
    enum class Move { loopStart, loopEnd, first, end, noLoop, loopAway };
    for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong})
        for (const Move move : {Move::loopStart, Move::loopEnd, Move::first, Move::end, Move::noLoop, Move::loopAway}) {
            CAPTURE(static_cast<int>(wrap), static_cast<int>(move));
            SampleView v = clean;
            v.wrap = wrap;
            v.loopA = 0.0;
            v.loopB = 4800.0;
            Setup s;
            s.stereo = false;
            const Take t = play({&m, v}, s, seconds(0.2), [&](Call& c) {
                keepInLoop(c);
                if (c.done != 64)
                    return;
                SampleView& f = c.view.file;
                switch (move) {
                case Move::loopStart:
                    f.loopA = 2160.0;
                    c.head.position += 2160.0;
                    break;
                case Move::loopEnd:
                    f.loopB = 3000.0;
                    break;
                case Move::first:
                    f.wrap = LoopWrap::none;
                    f.first = 2160;
                    c.head.position += 2160.0;
                    break;
                case Move::end:
                    f.frames = 3000;
                    break;
                case Move::noLoop:
                    f.wrap = LoopWrap::none;
                    break;
                case Move::loopAway:
                    f.loopA = 9600.0;
                    f.loopB = 14400.0;
                    c.head.position += 9600.0;
                    break;
                }
            });
            const bool intoLead = move == Move::loopEnd || move == Move::end;
            CHECK(largestStep(t.left) <= 1.05 * sineStep(55.0, 0.25) + (intoLead ? entryStep(0.25) : 0.0));
        }
}

TEST_CASE("Tune changed every call keeps the attack's read continuous, either way", "[dsp][partial]") {
    // The attack's law runs on output time, not on its read's distance at each call's pitch, so Tune alternating by 1,
    // 3, 6, 12 and 24 semitones, reversed from the end, forward from mid-sound and from the onset, steps no more than
    // the sine's own at the higher pitch.
    const auto x = sine(55.0, kRate, 2.0, 0.25);
    const SampleView v = monoView(x, kRate);
    const PartialModel m = analyse(v);
    for (const double semitones : {1.0, 3.0, 6.0, 12.0, 24.0})
        for (const double from : {static_cast<double>(x.size() - 1), 0.0, 0.5 * kRate}) {
            CAPTURE(semitones, from);
            Setup s;
            s.position = from;
            s.step = from > 0.5 * kRate ? -1.0 : 1.0;
            s.stereo = false;
            const Take t = play({&m, v}, s, seconds(0.1), [&](Call& c) {
                c.setup.pitch = std::exp2((c.index % 2 != 0 ? semitones : -semitones) / 12.0);
            });
            CHECK(largestStep(t.left) <= 1.05 * sineStep(55.0 * std::exp2(semitones / 12.0), 0.25));
        }
}

TEST_CASE("First, end, loop, head, direction and Tune changed every call play a steady tone without a click",
          "[dsp][partial]") {
    // As a cell drives the bank: a sine of 0.25 with a tone 200 times louder outside every bound the calls set (never
    // to be heard), each call a new first, end, loop, head, direction and pitch (within an octave either way), in calls
    // of 7 and 32 frames, with no loop, a loop and a ping-pong. The largest step allowed is the sine's own at the top
    // pitch and the bank's fastest crossfade (entryStep, 0.011): 55 Hz steps 0.0059 at most (its own 0.0036) and
    // 220 Hz 0.0144 (its own).
    for (const double hz : {55.0, 220.0}) {
        std::vector<float> x = sine(hz, kRate, 2.0, 0.25);
        for (std::size_t i = 0; i < x.size(); ++i)
            if (i < seconds(0.1) || i >= seconds(1.9))
                x[i] = static_cast<float>(50.0 * std::sin(kTau * 3000.0 * static_cast<double>(i) / kRate));
        const SampleView clean = monoView(x, kRate);
        const PartialModel m = analyse(clean);
        for (const LoopWrap wrap : {LoopWrap::none, LoopWrap::loop, LoopWrap::pingPong})
            for (const int block : {7, 32}) {
                CAPTURE(hz, static_cast<int>(wrap), block);
                SampleView v = clean;
                v.wrap = wrap;
                std::mt19937 random(11);
                std::uniform_real_distribution<double> unit(0.0, 1.0);
                Setup s;
                s.position = 0.3 * kRate;
                s.block = block;
                s.stereo = false;
                const Take t = play({&m, v}, s, seconds(1.0), [&](Call& c) {
                    SampleView& f = c.view.file;
                    f.first = seconds(0.1 + 0.3 * unit(random));
                    f.frames = seconds(1.6 + 0.3 * unit(random));
                    f.loopA = (0.5 + 0.4 * unit(random)) * kRate;
                    f.loopB = (1.1 + 0.4 * unit(random)) * kRate;
                    const double lo = wrap == LoopWrap::none ? static_cast<double>(f.first) : f.loopA;
                    const double hi = wrap == LoopWrap::none ? static_cast<double>(f.frames) : f.loopB;
                    c.head.position = lo + (hi - lo) * unit(random);
                    c.setup.step = unit(random) < 0.5 ? -1.0 : 1.0;
                    c.setup.pitch = std::exp2(2.0 * unit(random) - 1.0);
                });
                for (std::size_t i = 0; i < t.left.size(); ++i)
                    REQUIRE(std::isfinite(t.left[i]));
                CHECK(peak(t.left, 0, t.left.size()) <= 0.26);
                CHECK(largestStep(t.left) <= sineStep(2.0 * hz, 0.25) + entryStep(0.25));
            }
    }
}
