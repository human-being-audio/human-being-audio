// SPDX-License-Identifier: GPL-3.0-or-later
// What every sample engine reads with: the view and its loop, the band-limited read, the onsets and the attack law,
// and the spectral envelope Formant moves.
#include "SampleHits.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/dsp/sample_onsets.h>
#include <hba/dsp/sample_reader.h>
#include <hba/dsp/sample_view.h>
#include <hba/dsp/spectral_envelope.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

using Catch::Approx;
using namespace hba::dsp;
using namespace hba::dsp::test;

namespace {

constexpr double kTau = 2.0 * 3.14159265358979323846;

// The level of a sine at `hz` in y (a least-squares fit), in dB re `amplitude`.
double toneDb(const std::vector<float>& y, double hz, double rate, double amplitude) {
    std::complex<double> acc{};
    for (std::size_t i = 0; i < y.size(); ++i)
        acc += static_cast<double>(y[i]) * std::polar(1.0, -kTau * hz * static_cast<double>(i) / rate);
    return toDb(2.0 * std::abs(acc) / static_cast<double>(y.size()) / amplitude);
}

// Every onset in the view, first to last.
std::vector<double> onsetsOf(const SampleView& v) {
    OnsetFinder f;
    f.prepare();
    std::vector<double> found;
    double from = -1.0;
    while (true) {
        const double at = f.next(v, from, static_cast<double>(v.frames));
        if (at == OnsetFinder::kNone)
            return found;
        found.push_back(at);
        from = at;
    }
}

} // namespace

TEST_CASE("A view's direction is the sign of its step, -0 reading backwards", "[dsp][sample]") {
    CHECK(readDirection({0.0, 1.0}) == 1);
    CHECK(readDirection({0.0, 0.0}) == 1);
    CHECK(readDirection({0.0, -0.0}) == -1);
    CHECK(readDirection({0.0, -2.0}) == -1);
}

TEST_CASE("A loop folds positions round itself, or mirrored for ping-pong", "[dsp][sample]") {
    std::vector<float> x(1000, 0.0f);
    SampleView v = monoView(x, 48000.0);
    v.first = 100;
    v.loopA = 50.0; // clipped to first
    v.loopB = 300.0;
    v.wrap = LoopWrap::loop;
    const LoopSpan loop = loopSpan(v);
    REQUIRE(loop.active());
    CHECK(loop.a == 100.0);
    CHECK(loop.b == 300.0);
    CHECK(foldIntoLoop(loop, 350.0) == Approx(150.0));
    CHECK(foldIntoLoop(loop, 90.0) == Approx(290.0));

    // PingPong turns half a frame inside each end, where the reader's taps turn: at 99.5 and 299.5.
    v.wrap = LoopWrap::pingPong;
    const LoopSpan pp = loopSpan(v);
    CHECK(foldIntoLoop(pp, 350.0) == Approx(249.0));
    CHECK(foldIntoLoop(pp, 520.0) == Approx(120.0));
    CHECK(foldIntoLoop(pp, 90.0) == Approx(109.0));
    CHECK(foldIntoLoop(pp, 299.5) == Approx(299.5));
    CHECK(foldIntoLoop(pp, 99.5) == Approx(99.5));
    CHECK(inLoop(pp, 99.5));
    CHECK_FALSE(inLoop(loop, 99.5));

    v.wrap = LoopWrap::none;
    CHECK_FALSE(loopSpan(v).active());
    CHECK(foldIntoLoop(loopSpan(v), 350.0) == 350.0);
}

TEST_CASE("The reader gives a whole frame exactly and a constant as itself anywhere", "[dsp][sample]") {
    SampleReader reader;
    reader.prepare();
    std::vector<float> x(400);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(std::sin(0.37 * static_cast<double>(i)));
    const SampleView v = monoView(x, 48000.0);
    float l = 0, r = 0;
    for (const std::size_t i : {0u, 1u, 57u, 399u}) {
        reader.read(v, static_cast<double>(i), 1.0, l, r);
        CHECK(l == x[i]);
        CHECK(r == x[i]);
    }

    std::vector<float> ones(400, 0.25f);
    const SampleView c = monoView(ones, 48000.0);
    for (const double at : {100.25, 200.5, 300.875})
        for (const double rate : {0.3, 1.0, 1.7, 3.0}) {
            reader.read(c, at, rate, l, r);
            CHECK(l == Approx(0.25).margin(1.0e-6));
        }
}

TEST_CASE("The reader passes the band and stops what would fold back", "[dsp][sample]") {
    SampleReader reader;
    reader.prepare();
    constexpr double rate = 48000.0;
    // A fractional read of a tone well inside the band keeps its level.
    const std::vector<float> pass = sine(9000.0, rate, 0.5, 0.5);
    const SampleView pv = monoView(pass, rate);
    std::vector<float> y(8000);
    float l = 0, r = 0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        reader.read(pv, 4000.0 + 0.37 + static_cast<double>(i), 1.0, l, r);
        y[i] = l;
    }
    CHECK(std::abs(toneDb(y, 9000.0, rate, 0.5)) < 0.05);

    // Read three times as fast, a tone at 0.4 of the file's rate would fold back to 0.2: it is stopped.
    const std::vector<float> stop = sine(19200.0, rate, 1.0, 0.5);
    const SampleView sv = monoView(stop, rate);
    for (std::size_t i = 0; i < y.size(); ++i) {
        reader.read(sv, 1000.0 + 3.0 * static_cast<double>(i) + 0.21, 3.0, l, r);
        y[i] = l;
    }
    const double folded = std::abs(19200.0 * 3.0 - rate * 1.0); // 9600 Hz at the output rate
    CHECK(toneDb(y, folded, rate, 0.5) < -60.0);
}

TEST_CASE("The reader takes an octave level when reading fast", "[dsp][sample]") {
    std::vector<float> base(8192, 1.0f), half(4096, 2.0f), quarter(2048, 4.0f);
    SampleView v = monoView(base, 48000.0);
    v.level[0] = {half.data(), nullptr};
    v.level[1] = {quarter.data(), nullptr};
    v.levels = 2;
    CHECK(SampleReader::levelFor(v, 1.0) == 0);
    CHECK(SampleReader::levelFor(v, 2.5) == 1);
    CHECK(SampleReader::levelFor(v, 4.0) == 2);
    CHECK(SampleReader::levelFor(v, 40.0) == 2);
    SampleReader reader;
    reader.prepare();
    float l = 0, r = 0;
    reader.read(v, 4000.3, 5.0, l, r);
    CHECK(l == Approx(4.0f).margin(1.0e-5));
    reader.read(v, 4000.3, 2.0, l, r);
    CHECK(l == Approx(2.0f).margin(1.0e-5));
}

TEST_CASE("With octave levels made from the whole file, a cut and a loop read nothing past them", "[dsp][sample]") {
    // Loud outside [12000, 24000), silent inside: what a level made from the whole file holds near the cut.
    constexpr double rate = 48000.0;
    std::vector<float> x(48000, 0.0f);
    for (std::size_t i = 0; i < x.size(); ++i)
        if (i < 12000 || i >= 24000)
            x[i] = static_cast<float>(
                0.8 + 0.5 * std::sin(2.0 * 3.14159265358979323846 * 3000.0 * static_cast<double>(i) / rate));
    const Octaves o = octaves(x, 7);
    SampleView v = monoView(x, rate);
    o.attach(v);
    v.first = 12000;
    v.frames = 24000;
    SampleReader reader;
    reader.prepare();
    float l = 0, r = 0;
    for (const double speed : {1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, SampleReader::kMaxRate, 32.0, 64.0}) {
        CAPTURE(speed);
        float most = 0.0f;
        for (double at = 12000.0; at < 24000.0; at += 0.37) {
            reader.read(v, at, speed, l, r);
            most = std::max(most, std::abs(l));
        }
        CHECK(most < 1.0e-6f);
    }
    // A silent loop inside loud frames, read round it.
    std::vector<float> y(48000);
    for (std::size_t i = 0; i < y.size(); ++i)
        y[i] = i >= 14000 && i < 20000 ? 0.0f : 0.8f;
    const Octaves p = octaves(y, 7);
    for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong}) {
        SampleView lv = monoView(y, rate);
        p.attach(lv);
        lv.loopA = 14000.0;
        lv.loopB = 20000.0;
        lv.wrap = wrap;
        float most = 0.0f;
        for (const double speed : {2.0, 4.0, 8.0, SampleReader::kMaxRate})
            for (double at = 14000.0; at < 20000.0; at += 0.61) {
                reader.read(lv, at, speed, loopSpan(lv), l, r);
                most = std::max(most, std::abs(l));
            }
        CHECK(most < 1.0e-6f);
    }
}

TEST_CASE("A read nearing a cut crosses to the levels below without a step", "[dsp][sample]") {
    constexpr double rate = 48000.0, hz = 700.0;
    const std::vector<float> x = sine(hz, rate, 2.0);
    const Octaves o = octaves(x, 7);
    SampleView v = monoView(x, rate);
    o.attach(v);
    v.first = 2000;
    v.frames = 90000;
    SampleReader reader;
    reader.prepare();
    float l = 0, r = 0;
    for (const double speed : {2.0, 3.0, 5.0, 8.0, 12.0, SampleReader::kMaxRate}) {
        CAPTURE(speed);
        // From well inside up to where level 0's own kernel meets the cut.
        double worst = 0.0, change = 0.0, before = 0.0;
        bool first = true;
        for (double at = 84000.37; at < 90000.0 - 2.0 - SampleReader::kHalfTaps * speed; at += speed) {
            reader.read(v, at, speed, l, r);
            const double error = l - 0.5 * std::sin(2.0 * 3.14159265358979323846 * hz * at / rate);
            worst = std::max(worst, std::abs(error));
            if (!first)
                change = std::max(change, std::abs(error - before));
            before = error;
            first = false;
        }
        CHECK(worst < 2.0e-4);
        CHECK(change < 1.0e-4);
    }
}

TEST_CASE("The reader never reads outside the view, and a short loop reads only itself", "[dsp][sample]") {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> x(600, nan);
    for (std::size_t i = 200; i < 400; ++i)
        x[i] = 0.5f;
    SampleView v = monoView(x, 48000.0);
    v.first = 200;
    v.frames = 400;
    SampleReader reader;
    reader.prepare();
    float l = 0, r = 0;
    for (double at = 150.0; at < 450.0; at += 0.731) {
        reader.read(v, at, 1.6, l, r);
        REQUIRE(std::isfinite(l));
    }

    // A loop of 6 frames inside a ramp: the kernel's taps continue round it, never into the frames beside it.
    std::vector<float> ramp(100);
    for (std::size_t i = 0; i < ramp.size(); ++i)
        ramp[i] = i >= 40 && i < 46 ? 1.0f : 100.0f;
    SampleView lv = monoView(ramp, 48000.0);
    lv.loopA = 40.0;
    lv.loopB = 46.0;
    lv.wrap = LoopWrap::loop;
    reader.read(lv, 42.4, 1.0, loopSpan(lv), l, r);
    CHECK(l == Approx(1.0f).margin(1.0e-5));
    lv.wrap = LoopWrap::pingPong;
    reader.read(lv, 45.5, 2.0, loopSpan(lv), l, r);
    CHECK(l == Approx(1.0f).margin(1.0e-5));
}

TEST_CASE("A loop that begins or ends between frames reads at its seam as the unlooped file does", "[dsp][sample]") {
    constexpr double rate = 48000.0, tau = 6.283185307179586;
    SampleReader reader;
    reader.prepare();
    // A tone seamless round the loop: whole cycles in a loop's length, and for pingPong even about both turns. Each
    // read makes its own seam, then one SeamScope keeps the seam's taps for every read, as an engine's call does.
    // Placed inside the file, ending at its End, starting at its first frame, or filling the region from its first
    // frame to an End on the loop's last frame, where the continuations past both bounds are settled together.
    for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong})
        for (const int place : {0, 1, 2, 3})
            for (const double hz : {110.0, 1990.0, 7990.0, 15000.0})
                for (const int cycles : {3, 7}) {
                    const double length = cycles * rate / hz / (wrap == LoopWrap::pingPong ? 2.0 : 1.0);
                    double a = 20000.37;
                    std::size_t first = 0, frames = 60000;
                    if (place == 1) {
                        frames = 40000;
                        a = 40000.0 - length;
                    } else if (place == 2) {
                        first = 20000;
                        a = 20000.0;
                    } else if (place == 3) {
                        first = 20000;
                        a = 20000.0;
                        frames = static_cast<std::size_t>(std::ceil(a + length));
                    }
                    CAPTURE(wrap, place, hz, length);
                    const double turn = a - kPingPongTurn, w = tau * hz / rate;
                    std::vector<float> x(80000);
                    for (std::size_t i = 0; i < x.size(); ++i) {
                        const auto at = static_cast<double>(i);
                        x[i] = static_cast<float>(wrap == LoopWrap::loop ? 0.5 * std::sin(w * at + 0.3)
                                                                         : 0.5 * std::cos(w * (at - turn)));
                    }
                    SampleView looped = monoView(x, rate);
                    looped.first = first;
                    looped.frames = frames;
                    looped.loopA = a;
                    looped.loopB = a + length;
                    looped.wrap = wrap;
                    const SampleView whole = monoView(x, rate);
                    const LoopSpan span = loopSpan(looped);
                    const double lo = wrap == LoopWrap::loop ? a : turn;
                    const double hi = lo + length;
                    const auto worst = [&] {
                        double most = 0.0;
                        for (const double speed : {0.61, 1.0, 3.3})
                            for (double d = 0.0; d < 13.0 * speed; d += 0.173)
                                for (const double at : {lo + d, hi - 0.01 - d}) {
                                    float l = 0, r = 0, u = 0, v = 0;
                                    reader.read(looped, at, speed, span, l, r);
                                    reader.read(whole, at, speed, u, v);
                                    most = std::max(most, std::abs(static_cast<double>(l) - static_cast<double>(u)));
                                }
                        return 20.0 * std::log10(most / 0.5 + 1.0e-30);
                    };
                    // Settled, a loop that fills its region reads at -110 dB here, or at -105 shorter than the seam
                    // kernel, where frames past kMade read as the integer fold.
                    const bool short_ = place == 3 && length < 2 * SampleReader::kSeamHalfTaps;
                    const double floor = short_ ? -100.0 : -105.0;
                    CHECK(worst() < floor);
                    const SampleReader::SeamScope seams(reader);
                    CHECK(worst() < floor);
                }
}

TEST_CASE("A loop that fills its region reads within three times its frames' peak, however short", "[dsp][sample]") {
    // Noise looped from the region's first frame, or just past it, to an End on the loop's last frame or a few past:
    // the continuations past both bounds settle together. Under two frames, where a loop repeats at or above half the
    // rate, settling can grow what is left by up to 1.16 a pass and takes one pass; from two frames it contracts, by
    // 0.81 a pass at worst. Settled, the loudest read is 2.6 times the frames' peak (at 2.3 frames, where the
    // band-limited loop peaks between them; 2.0 before settling); 40 passes on a loop under two frames reach 26.
    SampleReader reader;
    reader.prepare();
    std::mt19937 rng(17);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    std::vector<float> x(2000);
    for (auto& v : x)
        v = noise(rng);
    for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong})
        for (const double past : {0.0, 0.45})
            for (const std::size_t extra : {std::size_t{0}, std::size_t{2}})
                for (double length = 1.01; length < 8.0; length += 0.0731) {
                    SampleView v = monoView(x, 48000.0);
                    v.first = 1000;
                    v.loopA = 1000.0 + past;
                    v.loopB = v.loopA + length;
                    v.frames = static_cast<std::size_t>(std::ceil(v.loopB)) + extra;
                    v.wrap = wrap;
                    float peak = 0.0f;
                    for (std::size_t i = v.first; i < v.frames; ++i)
                        peak = std::max(peak, std::abs(x[i]));
                    const double from = wrap == LoopWrap::pingPong ? v.loopA - kPingPongTurn : v.loopA;
                    float most = 0.0f;
                    const SampleReader::SeamScope seams(reader);
                    for (const double speed : {0.61, 1.0, 3.3})
                        for (double d = 0.0; d < length; d += 0.0713) {
                            float l = 0, r = 0;
                            reader.read(v, from + d, speed, loopSpan(v), l, r);
                            most = std::max(most, std::abs(l));
                        }
                    CAPTURE(wrap, past, extra, length, most / peak);
                    CHECK(most < 3.0f * peak);
                }
}

TEST_CASE("A loop that ends between frames reads beside it only as far as the seam kernel reaches", "[dsp][sample]") {
    SampleReader reader;
    reader.prepare();
    for (const LoopWrap wrap : {LoopWrap::loop, LoopWrap::pingPong})
        for (const bool atEnd : {false, true}) {
            CAPTURE(wrap, atEnd);
            // Clear of the bounds the seam kernel reaches its own half-width beside the loop; where the loop runs to
            // the End, the continuation past it is read a whole number of loops inward, up to twice as far.
            const double a = 100.3, b = 105.8;
            const double reach = atEnd ? 2 * SampleReader::kSeamHalfTaps + 2 : SampleReader::kSeamHalfTaps + 1;
            std::vector<float> x(200);
            for (std::size_t i = 0; i < x.size(); ++i) {
                const auto at = static_cast<double>(i);
                x[i] = at > a - reach && at < b + reach ? 1.0f : 100.0f;
            }
            SampleView v = monoView(x, 48000.0);
            v.frames = atEnd ? 106 : 200;
            v.loopA = a;
            v.loopB = b;
            v.wrap = wrap;
            const auto worst = [&] {
                float most = 0.0f;
                for (const double speed : {1.0, 2.0})
                    for (double at = a - 0.5; at < b; at += 0.137) {
                        float l = 0, r = 0;
                        reader.read(v, at, speed, loopSpan(v), l, r);
                        most = std::max(most, std::abs(l - 1.0f));
                    }
                return most;
            };
            CHECK(worst() < 1.0e-5f);
            // A SeamScope's kept taps reach no further than a read's own.
            const SampleReader::SeamScope seams(reader);
            CHECK(worst() < 1.0e-5f);
        }
}

TEST_CASE("The attack law rises over the lead, holds and falls", "[dsp][sample]") {
    CHECK(attackGain(-kAttackLeadSeconds - 1.0e-4, false) == 0.0);
    CHECK(attackGain(-0.5 * kAttackLeadSeconds, false) == Approx(0.5));
    CHECK(attackGain(0.0, false) == 1.0);
    CHECK(attackGain(kAttackHoldSeconds - 1.0e-6, false) == 1.0);
    CHECK(attackGain(kAttackHoldSeconds + 0.5 * kAttackFadeSeconds, false) == Approx(0.5));
    CHECK(attackGain(kAttackHoldSeconds + kAttackFadeSeconds, false) == 0.0);
    CHECK(attackGain(-0.5 * kAttackLeadSeconds, true) == 1.0);
}

TEST_CASE("Onsets are found within a frame, a frame at a time as at once", "[dsp][sample]") {
    for (const double rate : {44100.0, 96000.0, 192000.0}) {
        const Loop loop = hitLoop(rate);
        const std::vector<double> found = onsetsOf(stereoView(loop.left, loop.right, loop.rate));
        INFO(rate << " Hz");
        REQUIRE(found.size() == loop.onsets.size());
        for (std::size_t i = 0; i < found.size(); ++i)
            CHECK(std::abs(found[i] - static_cast<double>(loop.onsets[i])) <= 1.0);
    }

    const Loop loop = hitLoop(48000.0);
    const SampleView v = stereoView(loop.left, loop.right, loop.rate);
    const std::vector<double> found = onsetsOf(v);
    REQUIRE(found.size() == loop.onsets.size());
    for (std::size_t i = 0; i < found.size(); ++i)
        CHECK(std::abs(found[i] - static_cast<double>(loop.onsets[i])) <= 1.0);

    // The head moving one frame a call finds the same onsets.
    OnsetFinder walk;
    walk.prepare();
    std::vector<double> walked;
    for (std::size_t i = 0; i + 1 < v.frames; ++i) {
        const double at = walk.next(v, static_cast<double>(i), static_cast<double>(i + 1));
        if (at != OnsetFinder::kNone)
            walked.push_back(at);
    }
    CHECK(walked == found);

    // Backwards, the largest onset below where it is asked.
    OnsetFinder back;
    back.prepare();
    CHECK(back.next(v, static_cast<double>(loop.onsets[3]) - 1.0, 0.0) == found[2]);
    CHECK(back.next(v, found[3] + 1.0, 0.0) == found[3]);

    // A view cut short finds none past its end.
    SampleView cut = v;
    cut.frames = loop.onsets[2] - 100;
    CHECK(back.next(cut, static_cast<double>(loop.onsets[1]) + 10.0, static_cast<double>(v.frames)) ==
          OnsetFinder::kNone);
}

TEST_CASE("Onsets are answered whole however far a query reaches, forwards or backwards, the nearest first",
          "[dsp][sample]") {
    // Hits apart, a roll of more onsets than one scan holds (24 and 40 ms apart, so that no hit is the edge of a
    // wave), then hits further apart than one scan reaches. What a head walking through finds a piece at a time is
    // what every query asks, from one finder kept between them or a fresh one, at the smallest size prepare gives.
    for (const double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        CAPTURE(rate);
        std::vector<float> x(static_cast<std::size_t>(10.5 * rate), 0.0f);
        std::vector<double> planted;
        int n = 0;
        for (double t = 0.1; t < 2.6; t += 0.21 + 0.09 * (n % 3), ++n)
            planted.push_back(std::floor(t * rate));
        const std::size_t rollFrom = planted.size();
        for (double t = 2.8; t < 5.6; t += n % 2 == 0 ? 0.024 : 0.040, ++n)
            planted.push_back(std::floor(t * rate));
        const std::size_t rollTo = planted.size();
        for (const double t : {6.6, 8.1, 9.9})
            planted.push_back(std::floor(t * rate));
        for (std::size_t i = 0; i < planted.size(); ++i) {
            const bool roll = i >= rollFrom && i < rollTo;
            addHit(x, static_cast<std::size_t>(planted[i]), rate, roll ? Hit::hat : kHits[i % 3],
                   static_cast<std::uint32_t>(i + 1), roll ? 0.9 : 0.8);
        }
        const SampleView v = monoView(x, rate);

        std::vector<double> walked;
        OnsetFinder walk;
        walk.prepare(OnsetFinder::kMinCells);
        for (double f = -1.0; f < static_cast<double>(x.size()); f += 256.0)
            if (const double at = walk.next(v, f, f + 256.0); at != OnsetFinder::kNone)
                walked.push_back(at);
        // What it walked through are the hits planted, all but a few of the roll's, each within a cell of where it
        // was planted.
        REQUIRE(walked.size() + 4 >= planted.size());
        for (const double at : walked) {
            double nearest = 1.0e300;
            for (const double p : planted)
                nearest = std::min(nearest, std::abs(at - p));
            CHECK(nearest <= 0.0005 * rate);
        }
        const auto rolled = std::count_if(walked.begin(), walked.end(),
                                          [&](double at) { return at >= planted[rollFrom] - 1.0 && at < 5.6 * rate; });
        CHECK(rolled > 64);

        const auto expected = [&](double from, double to) {
            if (to > from) {
                for (const double at : walked)
                    if (at > from && at <= to)
                        return at;
            } else {
                for (auto it = walked.rbegin(); it != walked.rend(); ++it)
                    if (*it < from && *it >= to)
                        return *it;
            }
            return OnsetFinder::kNone;
        };
        OnsetFinder kept;
        kept.prepare(OnsetFinder::kMinCells);
        Noise noise{static_cast<std::uint32_t>(rate)};
        const double length = static_cast<double>(x.size());
        for (int q = 0; q < 600; ++q) {
            const double from = (0.5 + 0.55 * noise.next()) * length;
            const double reach = q % 3 == 0 ? 512.0 : q % 3 == 1 ? 0.6 * rate : 1.2 * length;
            const double to = from + (noise.next() < 0.0 ? -1.0 : 1.0) * reach * (0.5 + 0.5 * noise.next());
            CAPTURE(q, from, to);
            CHECK(kept.next(v, from, to) == expected(from, to));
            if (q % 20 == 0) {
                OnsetFinder fresh;
                fresh.prepare(OnsetFinder::kMinCells);
                CHECK(fresh.next(v, from, to) == expected(from, to));
            }
        }
        // Backwards from the end of the roll, from the end of the file, and forwards over the long gaps: the
        // nearest onset, however many lie beyond it.
        OnsetFinder back;
        back.prepare(OnsetFinder::kMinCells);
        CHECK(back.next(v, 5.6 * rate, 0.0) == expected(5.6 * rate, 0.0));
        CHECK(back.next(v, length, -1.0) == walked.back());
        CHECK(back.next(v, 9.8 * rate, 0.0) == expected(9.8 * rate, 0.0));
        OnsetFinder ahead;
        ahead.prepare(OnsetFinder::kMinCells);
        CHECK(ahead.next(v, 6.7 * rate, length) == expected(6.7 * rate, length));
        CHECK(ahead.next(v, 0.0, 0.05 * rate) == OnsetFinder::kNone);
    }
}

TEST_CASE("A held low tone's own swing is no onset", "[dsp][sample]") {
    constexpr double rate = 48000.0;
    std::vector<float> x(static_cast<std::size_t>(2.0 * rate));
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = static_cast<double>(i) / rate;
        x[i] = static_cast<float>(0.4 * std::sin(kTau * 45.0 * t) + 0.3 * std::sin(kTau * 61.0 * t) +
                                  0.05 * std::sin(kTau * 1500.0 * t));
    }
    OnsetFinder f;
    f.prepare();
    const SampleView v = monoView(x, rate);
    const double start = f.next(v, -1.0, 10.0);
    CHECK((start >= 0.0 && start <= 2.0));
    CHECK(f.next(v, 10.0, static_cast<double>(x.size())) == OnsetFinder::kNone);
}

TEST_CASE("A held low wave's edges are no onsets, down to 20 Hz", "[dsp][sample]") {
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (const LowWave w : kLowWaves)
            for (const double hz : {20.0, 30.0, 40.0, 50.0}) {
                std::vector<float> x(static_cast<std::size_t>(1.2 * rate), 0.0f);
                const auto start = static_cast<std::size_t>(0.1 * rate);
                addLowWave(x, start, rate, w, hz, 0.5);
                const std::vector<double> found = onsetsOf(monoView(x, rate));
                INFO(lowWaveName(w) << " at " << hz << " Hz, " << rate << " Hz");
                REQUIRE(found.size() == 1);
                // The wave starts where a saw or a square is still near zero.
                CHECK(std::abs(found[0] - static_cast<double>(start)) < 0.0005 * rate);
            }
}

TEST_CASE("A flam's grace note and its stroke are two onsets", "[dsp][sample]") {
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (const Hit h : kHits) {
            std::vector<float> x(static_cast<std::size_t>(0.5 * rate), 0.0f);
            const auto grace = static_cast<std::size_t>(0.05 * rate);
            const auto stroke = grace + static_cast<std::size_t>(0.015 * rate);
            addHit(x, grace, rate, h, 1, std::pow(10.0, -10.0 / 20.0));
            addHit(x, stroke, rate, h, 2);
            const std::vector<double> found = onsetsOf(monoView(x, rate));
            INFO(hitName(h) << " at " << rate << " Hz");
            REQUIRE(found.size() == 2);
            CHECK(std::abs(found[0] - static_cast<double>(grace)) <= 1.0);
            CHECK(std::abs(found[1] - static_cast<double>(stroke)) <= 1.0);
        }
}

TEST_CASE("A kick over a held low saw is found wherever it falls on the saw's cycle", "[dsp][sample]") {
    constexpr int kPlaces = 32;
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (int place = 0; place < kPlaces; ++place) {
            std::vector<float> x(static_cast<std::size_t>(0.8 * rate), 0.0f);
            const auto start = static_cast<std::size_t>(0.1 * rate);
            // The saw's peak 13 dB under the kick's.
            addLowWave(x, start, rate, LowWave::saw, 40.0, 0.2);
            const double at = 0.5 + 0.025 * static_cast<double>(place) / kPlaces;
            const auto kick = static_cast<std::size_t>(at * rate);
            addHit(x, kick, rate, Hit::kick);
            const std::vector<double> found = onsetsOf(monoView(x, rate));
            INFO("kick " << place << "/" << kPlaces << " of a period on, at " << rate << " Hz");
            REQUIRE(found.size() == 2);
            CHECK(std::abs(found[0] - static_cast<double>(start)) < 0.0005 * rate);
            CHECK(found[1] - static_cast<double>(kick) >= -1.0);
            CHECK(found[1] - static_cast<double>(kick) < 0.001 * rate);
        }
}

TEST_CASE("A flat spectrum has no formant to move; a resonance moves with the ratio", "[dsp][sample]") {
    SpectralEnvelope flat;
    flat.clear();
    for (double hz = 10.0; hz < 22000.0; hz += 10.0)
        flat.add(hz, 1.0);
    flat.finish();
    for (const double hz : {1000.0, 5000.0, 10000.0})
        CHECK(flat.formantGain(hz, 1.5) == Approx(1.0).margin(0.03));

    SpectralEnvelope peak;
    peak.clear();
    for (double hz = 10.0; hz < 22000.0; hz += 10.0) {
        const double d = std::log2(hz / 1000.0);
        peak.add(hz, std::exp(-d * d / 0.05) + 1.0e-3);
    }
    peak.finish();
    // Up an octave: what was at 1 kHz is now at 2 kHz.
    const double up = peak.formantGain(2000.0, 2.0);
    CHECK(up > 10.0);
    CHECK(peak.formantGain(1000.0, 2.0) < 1.0);
    CHECK(peak.formantGain(1000.0, 1.0) == 1.0);
    CHECK(20.0 * std::log10(up) <= kFormantLimitDb + 1.0e-9);

    SpectralEnvelope none;
    none.clear();
    none.finish();
    CHECK(none.formantGain(1000.0, 2.0) == 1.0);
}

TEST_CASE("Noise between partials shapes a spectrum only where it stands above them", "[dsp][sample]") {
    const auto shape = [](double noiseBetween, double noiseAbove) {
        SpectralEnvelope env;
        env.clear();
        for (const double hz : {523.0, 1046.0, 1569.0, 2092.0})
            env.addPartial(hz, 1.0);
        for (std::size_t b = 0; b < static_cast<std::size_t>(kBarkCount); ++b) {
            const double width = kBarkEdgesHz[b + 1] - kBarkEdgesHz[b];
            env.add(kBarkCentersHz[b], width * (kBarkCentersHz[b] < 2092.0 ? noiseBetween : noiseAbove));
        }
        env.finish();
        return env;
    };
    const SpectralEnvelope clean = shape(0.0, 0.0), floor = shape(1.0e-8, 1.0e-8), loud = shape(1.0, 1.0e-8);
    // The floor leaves the shape under the partials as it is with none, and is the shape above them.
    for (const double hz : {150.0, 523.0, 800.0, 1200.0, 1700.0})
        CHECK(std::abs(20.0 * std::log10(floor.level(hz) / clean.level(hz))) < 0.1);
    CHECK(floor.level(6000.0) < 1.0e-2 * clean.level(6000.0));
    // Noise louder than the partials on either side is the sound's own.
    CHECK(loud.level(kBarkCentersHz[7]) > 5.0 * clean.level(kBarkCentersHz[7]));
}
