// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Rig.h"

#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <limits>
#include <utility>

namespace {
using P = xd::ParamId;

rig::Stereo testChord(int frames, double rate = 48000.0) {
    rig::Stereo chord(frames);
    for (std::size_t i = 0; i < chord.l.size(); ++i) {
        const double w = rig::kTwoPi * static_cast<double>(i) / rate;
        chord.l[i] = static_cast<float>(0.17 * std::sin(82 * w) + 0.10 * std::sin(637 * w) + 0.09 * std::sin(3853 * w));
        chord.r[i] = static_cast<float>(0.15 * std::sin(93 * w) + 0.09 * std::sin(482 * w) + 0.11 * std::sin(4786 * w));
    }
    return chord;
}

xd::Params driven() {
    auto p = rig::still();
    p[P::drive] = 18;
    p[P::bias] = 0.27f;
    p[P::edge] = 0.34f;
    p[P::fold] = 0.22f;
    p[P::outputGain] = -6;
    for (auto id : xd::kLinks)
        p[id] = 1;
    return p;
}

double peakDiff(const rig::Stereo& a, const rig::Stereo& b) {
    float worst = 0;
    for (std::size_t i = 0; i < a.l.size(); ++i)
        worst = std::max({worst, std::abs(a.l[i] - b.l[i]), std::abs(a.r[i] - b.r[i])});
    return worst;
}
} // namespace

TEST_CASE("The seven audition taps rebuild the complete wet signal and any independent link balance", "[engine]") {
    const auto shape = GENERATE(xd::Shape::classic, xd::Shape::draw);
    for (double rate : {44100., 48000., 96000.}) {
        const auto input = testChord(4096, rate);
        for (int factor : xd::kQualityFactors) {
            CAPTURE(rate, factor);
            auto p = driven();
            p[P::shape] = static_cast<float>(shape);
            const auto full = rig::play(p, input, rate, factor);
            p[P::lowMid] = 0;
            p[P::lowHigh] = 0.9f;
            p[P::midHigh] = 0.26f;
            p[P::trio] = 0.29f;
            const auto selective = rig::play(p, input, rate, factor);
            REQUIRE(peakDiff(full, selective) > 0.01);
            rig::Stereo sum(input.frames()), weighted(input.frames());
            p[P::mix] = 0;
            for (auto id : xd::kReturns)
                p[id] = -24;
            for (std::size_t i = 0; i < xd::Stems{}.size(); ++i) {
                p[P::solo] = static_cast<float>(i + 1);
                const auto tap = rig::play(p, input, rate, factor);
                const float weight = i < 3 ? 1.0f : p[xd::kLinks[i - 3]];
                for (std::size_t n = 0; n < input.l.size(); ++n) {
                    sum.l[n] += tap.l[n];
                    sum.r[n] += tap.r[n];
                    weighted.l[n] += weight * tap.l[n];
                    weighted.r[n] += weight * tap.r[n];
                }
            }
            CHECK(peakDiff(full, sum) < 2.e-6);
            CHECK(peakDiff(selective, weighted) < 2.e-6);
        }
    }
}

TEST_CASE("Links and Delta subtract only what they promise at the current Mix and Spread", "[engine][monitor]") {
    auto p = driven();
    p[P::shape] = static_cast<float>(GENERATE(xd::Shape::classic, xd::Shape::draw));
    p[P::inputGain] = 3;
    p[P::lowWet] = 0;
    p[P::midWet] = .47f;
    p[P::midOut] = -5;
    p[P::highFeed] = 6;
    p[P::lowMid] = .28f;
    p[P::trio] = .41f;
    p[P::mix] = .63f;
    p[P::spread] = .75f;
    const auto input = testChord(4096);
    for (int factor : xd::kQualityFactors) {
        CAPTURE(factor);
        const auto mix = rig::play(p, input, 48000., factor);
        for (const auto monitor : {xd::Monitor::links, xd::Monitor::delta}) {
            CAPTURE(static_cast<int>(monitor));
            auto ref = p;
            if (monitor == xd::Monitor::links) {
                for (const auto id : xd::kLinks)
                    ref[id] = 0;
            } else {
                ref[P::mix] = 0;
            }
            auto sum = rig::play(ref, input, 48000., factor);
            auto audition = p;
            audition[P::monitor] = static_cast<float>(monitor);
            const auto change = rig::play(audition, input, 48000., factor);
            REQUIRE(peakDiff(mix, sum) > .001);
            for (std::size_t i = 0; i < sum.l.size(); ++i) {
                sum.l[i] += change.l[i];
                sum.r[i] += change.r[i];
            }
            CHECK(peakDiff(mix, sum) < 1.e-6);
            audition[P::mix] = 0;
            CHECK(peakDiff(rig::play(audition, input, 48000., factor), rig::Stereo(input.frames())) == 0);
            audition[P::solo] = ref[P::solo] = 5;
            CHECK(peakDiff(rig::play(audition, input), rig::play(ref, input)) == 0);
        }
    }
}

TEST_CASE("Delta stays silent through moving splits on a clean path from mono to stereo", "[engine][monitor]") {
    auto engine = rig::makeEngine(48000, 4);
    auto p = driven();
    for (const auto id : xd::kBandWet)
        p[id] = 0;
    for (const auto id : xd::kLinks)
        p[id] = 0;
    p[P::monitor] = static_cast<float>(xd::Monitor::delta);
    const auto stereo = testChord(1037);
    auto mono = stereo;
    mono.r = mono.l;
    const rig::Stereo silence(stereo.frames());
    for (int i = 0; i < 5; ++i) {
        p[P::lowSplit] = i % 2 ? 400.f : 64.f;
        p[P::highSplit] = i % 2 ? 12000.f : 1400.f;
        p[P::mix] = i % 2 ? .7f : 1.f;
        CHECK(peakDiff(silence, rig::play(*engine, p, i == 0 ? mono : stereo, 53)) < 1.e-7);
    }
}

TEST_CASE("Monitor hands off to solos smoothly and reset clears the previous tap", "[engine][monitor]") {
    auto p = driven();
    const auto input = testChord(1536);
    auto a = rig::makeEngine(48000, 4);
    auto b = rig::makeEngine(48000, 4);
    for (const auto& [monitor, solo] : {std::pair{xd::Monitor::links, 0.f}, std::pair{xd::Monitor::delta, 0.f},
                                        std::pair{xd::Monitor::delta, 3.f}, std::pair{xd::Monitor::normal, 0.f}}) {
        const auto base = rig::play(*a, p, input);
        const auto same = rig::play(*b, p, input);
        REQUIRE(peakDiff(base, same) < 1.e-6);
        const auto old = p;
        p[P::monitor] = static_cast<float>(monitor);
        p[P::solo] = solo;
        const auto stay = rig::play(*b, old, input);
        const auto moved = rig::play(*a, p, input);
        const auto at = static_cast<std::size_t>(a->latencySamples());
        CHECK(std::abs(moved.l[at] - stay.l[at]) < .003f);
        CHECK(peakDiff(moved, stay) > .01);
        a->reset();
        b->reset();
    }
}

TEST_CASE("Dry, parallel and wet null on the linear part of the hard knee or Draw", "[engine]") {
    auto p = rig::still();
    p[P::shape] = static_cast<float>(GENERATE(xd::Shape::classic, xd::Shape::draw));
    p[P::drive] = 0;
    p[P::edge] = 1;
    const auto input = testChord(8192);
    p[P::mix] = 0;
    const auto dry = rig::play(p, input);
    p[P::mix] = 0.5f;
    CHECK(peakDiff(dry, rig::play(p, input)) < 1.e-6);
    p[P::mix] = 1;
    CHECK(peakDiff(dry, rig::play(p, input)) < 1.e-6);
    p[P::inputGain] = 12;
    p[P::mix] = 0;
    CHECK(peakDiff(dry, rig::play(p, input)) == 0);
}

TEST_CASE("Spread changes only the side signal of the interactions", "[engine]") {
    auto p = driven();
    const auto input = testChord(4096);
    p[P::spread] = -1;
    const auto narrow = rig::play(p, input);
    p[P::spread] = 1;
    const auto wide = rig::play(p, input);
    REQUIRE(peakDiff(narrow, wide) > 0.01);
    float worst = 0;
    for (std::size_t i = 0; i < wide.l.size(); ++i)
        worst = std::max(worst, std::abs((wide.l[i] + wide.r[i]) - (narrow.l[i] + narrow.r[i])));
    CHECK(worst < 1.e-6f);
    for (auto id : xd::kLinks)
        p[id] = 0;
    const auto bands = rig::play(p, input);
    p[P::spread] = -1;
    CHECK(peakDiff(bands, rig::play(p, input)) == 0);
}

TEST_CASE("Control timing and the seven nonlinear paths survive irregular blocks and reset", "[engine]") {
    auto engine = rig::makeEngine(48000, 4, xd::defaultRoutes());
    const auto input = testChord(5059);
    auto p = xd::Params::defaults();
    p[P::macro1] = 0.68f;
    p[P::motion] = 1;
    const auto a = rig::play(*engine, p, input, 256);
    engine->reset();
    const auto b = rig::play(*engine, p, input, 7);
    CHECK(peakDiff(a, b) == 0);
}

TEST_CASE("The retrigger clock integrates tempo changes without moving the note's past beats", "[engine]") {
    auto engine = rig::makeEngine(48000, 2);
    engine->noteOn(60);
    auto p = xd::Params::defaults();
    p[P::mod1Mode] = static_cast<float>(xd::ModMode::retrig);
    rig::Stereo silence(480);
    for (int block = 0; block < 10; ++block)
        engine->process(p, {120, 0, false}, silence.l.data(), silence.r.data(), silence.frames());
    engine->process(p, {60, 0, false}, silence.l.data(), silence.r.data(), 1);
    CHECK(engine->telemetry().modClock[0] == Catch::Approx(0.2));
}

TEST_CASE("A sidechain alone lights the follower until it releases back to silence", "[engine]") {
    auto engine = rig::makeEngine(48000, 2);
    auto p = rig::still();
    p[P::envSource] = 1;
    p[P::envRelease] = 500;
    rig::Stereo silence(480);
    const auto sc = testChord(480);
    engine->process(p, {}, silence.l.data(), silence.r.data(), 480, sc.l.data(), sc.r.data());
    REQUIRE(engine->telemetry().envLevel > 0.01f);
    CHECK(engine->telemetry().active);
    rig::play(*engine, p, rig::Stereo(18240));
    CHECK(engine->telemetry().envLevel > 0.001f);
    CHECK(engine->telemetry().active);
    rig::play(*engine, p, rig::Stereo(110400));
    CHECK_FALSE(engine->telemetry().active);
}

TEST_CASE("The follower hears the input when no sidechain is connected", "[engine]") {
    const auto heard = [](xd::EnvSource source, bool connected) {
        auto engine = rig::makeEngine(48000, 2);
        auto p = rig::still();
        p[P::envSource] = static_cast<float>(source);
        auto io = testChord(9600);
        const rig::Stereo silence(9600);
        engine->process(p, {}, io.l.data(), io.r.data(), io.frames(), connected ? silence.l.data() : nullptr,
                        connected ? silence.r.data() : nullptr);
        return engine->telemetry().envLevel;
    };
    CHECK(heard(xd::EnvSource::input, false) > 0.1f);
    CHECK(heard(xd::EnvSource::sidechain, false) == heard(xd::EnvSource::input, false));
    CHECK(heard(xd::EnvSource::sidechain, true) == 0.0f);
}

TEST_CASE("Limiter contains every tap at extreme drive, including after invalid input", "[engine]") {
    for (double rate : {22050.0, 44100.0, 96000.0, 192000.0}) {
        auto engine = rig::makeEngine(rate, 8);
        auto p = driven();
        p[P::limit] = 1;
        p[P::ceiling] = -6;
        for (auto id : {P::drive, P::bias, P::fold, P::spread, P::outputGain, P::inputGain, P::highSplit, P::lowFeed,
                        P::midFeed, P::highFeed})
            p[id] = xd::spec(id).max;
        p[P::trim] = 0;
        auto input = testChord(2048, rate);
        input.l[22] = std::numeric_limits<float>::infinity();
        input.r[91] = std::numeric_limits<float>::quiet_NaN();
        for (std::size_t i = 0; i < xd::choices::solo.size(); ++i) {
            p[P::solo] = static_cast<float>(i);
            const auto out = rig::play(*engine, p, input);
            const auto safe = [](float x) { return std::isfinite(x) && std::abs(x) < 0.50119f; };
            CAPTURE(i, rate);
            REQUIRE(std::all_of(out.l.begin(), out.l.end(), safe));
            REQUIRE(std::all_of(out.r.begin(), out.r.end(), safe));
        }
        CHECK(engine->telemetry().outPeakL > 0);
        engine->reset();
        const rig::Stereo silence(512);
        CHECK(peakDiff(silence, rig::play(*engine, p, silence)) == 0);
    }
}

TEST_CASE("Drive Braid sustains stereo processing in real time at each quality", "[engine][timing]") {
    constexpr int seconds = 3;
    const auto input = testChord(48000 * seconds);
    auto p = xd::Params::defaults();
    p[P::shape] = static_cast<float>(GENERATE(xd::Shape::classic, xd::Shape::draw));
    p[P::macro3] = 0.75f;
    for (int factor : xd::kQualityFactors) {
        auto engine = rig::makeEngine(48000, factor, xd::defaultRoutes());
        const auto start = std::chrono::steady_clock::now();
        const auto output = rig::play(*engine, p, input, 64);
        const std::chrono::duration<double> cost = std::chrono::steady_clock::now() - start;
        WARN(xd::choices::shape[static_cast<std::size_t>(p[P::shape])]
             << " " << factor << "x stereo at 48 kHz, 64 frames: " << cost.count() * 100 / seconds << "% of one core");
        CHECK(peakDiff(output, input) > 0);
        CHECK(cost.count() < seconds);
    }
}

TEST_CASE("The stopped sync clock picks up exactly one sample past the host", "[engine][continuity]") {
    auto engine = rig::makeEngine(48000, 2);
    auto p = xd::Params::defaults();
    rig::Stereo silence(480);
    engine->process(p, {120, 4, true}, silence.l.data(), silence.r.data(), 480);
    engine->process(p, {60, 0, false}, silence.l.data(), silence.r.data(), 1);
    CHECK(engine->telemetry().modClock[0] == Catch::Approx(4.02).margin(1.e-10).epsilon(1.e-10));
}

TEST_CASE("Mono passages respect stereo crossover tails and keep both channels ready for the next split", "[engine]") {
    auto p = driven();
    p[P::shape] = static_cast<float>(GENERATE(xd::Shape::classic, xd::Shape::draw));
    p[P::spread] = 0;
    p[P::outputGain] = -12;
    auto input = testChord(8192);
    for (std::size_t i = 0; i < input.l.size(); ++i)
        if (i < 1234 || (i >= 2345 && i < 6900))
            input.r[i] = input.l[i];
    auto left = input, right = input;
    left.r = left.l;
    right.l = right.r;
    for (const int factor : xd::kQualityFactors) {
        CAPTURE(factor);
        const auto stereo = rig::play(p, input, 48000, factor);
        CHECK(stereo.l == rig::play(p, left, 48000, factor).l);
        CHECK(stereo.r == rig::play(p, right, 48000, factor).r);
        CHECK(stereo.l[3100] != stereo.r[3100]);
    }
}

TEST_CASE("Clean bands preserve their exact dry reference while still feeding the interaction taps",
          "[engine][transfer]") {
    const auto chord = testChord(4096);
    for (int quality : xd::kQualityFactors) {
        auto p = driven();
        p[P::inputGain] = 9;
        p[P::lowFeed] = 12;
        p[P::midFeed] = -10;
        p[P::highFeed] = 4;
        p[P::trim] = 1;
        for (auto id : xd::kLinks)
            p[id] = 0;
        const auto wet = rig::play(p, chord, 48000, quality);
        p[P::mix] = 0;
        const auto dry = rig::play(p, chord, 48000, quality);
        REQUIRE(peakDiff(wet, dry) > .02);
        p[P::mix] = 1;
        for (auto id : xd::kBandWet)
            p[id] = 0;
        CHECK(peakDiff(dry, rig::play(p, chord, 48000, quality)) < 1.e-6);
        for (int tap = 1; tap <= 7; ++tap) {
            p[P::solo] = static_cast<float>(tap);
            auto wetBand = p;
            for (auto id : xd::kBandWet)
                wetBand[id] = 1;
            const auto solo = rig::play(p, chord, 48000, quality);
            const auto shaped = rig::play(wetBand, chord, 48000, quality);
            CAPTURE(quality, tap);
            if (tap <= 3) {
                CHECK(peakDiff(solo, shaped) > .001);
                wetBand[xd::kBandWet[static_cast<std::size_t>(tap - 1)]] = 0;
                CHECK(peakDiff(solo, rig::play(wetBand, chord, 48000, quality)) == 0.);
            } else {
                CHECK(peakDiff(solo, shaped) == 0.);
            }
        }
    }
}

TEST_CASE("Shape switches fade and moving Draw points survive irregular callback sizes", "[engine][transfer]") {
    auto p = rig::still();
    p[P::drive] = 0;
    p[P::edge] = 1;
    for (auto id : xd::kLinks)
        p[id] = 1;
    rig::Stereo constant(1024);
    std::fill(constant.l.begin(), constant.l.end(), .5f);
    constant.r = constant.l;
    auto engine = rig::makeEngine(48000, 4);
    rig::play(*engine, p, constant);
    p[P::shape] = static_cast<float>(xd::Shape::draw);
    for (std::size_t i = 0; i < xd::kPoints.size(); ++i)
        p[xd::kPoints[i]] = -xd::pointX(i);
    const auto inverted = rig::play(*engine, p, constant);
    CHECK(inverted.l.back() < -.1f);
    double worst = 0;
    for (std::size_t i = 1; i < inverted.l.size(); ++i)
        worst = std::max(worst, std::abs(static_cast<double>(inverted.l[i]) - inverted.l[i - 1]));
    CHECK(worst < .02);

    const auto input = testChord(73);
    auto other = rig::makeEngine(48000, 4);
    engine->reset();
    for (int block = 0; block < 40; ++block) {
        p[P::shape] = static_cast<float>(block % 5);
        p[P::lowWet] = static_cast<float>(block % 2);
        for (auto id : xd::kPoints)
            p[id] = block % 2 == 0 ? 1.f : -1.f;
        const auto whole = rig::play(*engine, p, input);
        const auto split = rig::play(*other, p, input, 7);
        CHECK(peakDiff(whole, split) == 0);
    }
}

TEST_CASE("A sharp Draw curve keeps foldback off a bright fundamental at every quality", "[engine][transfer]") {
    // One coherent second. All links at unity make the tone a single full-band shaper test.
    constexpr int rate = 48000;
    constexpr int hz = 3521;
    constexpr std::array<float, 16> points{-.42f, -.06f, .12f, -.17f, -.5f,  -.76f, -.58f, -.26f,
                                           .22f,  .41f,  .52f, .28f,  -.06f, -.23f, .09f,  .53f};
    auto p = driven();
    p[P::shape] = static_cast<float>(xd::Shape::draw);
    p[P::drive] = 20;
    for (std::size_t i = 0; i < points.size(); ++i)
        p[xd::kPoints[i]] = points[i];
    rig::Stereo input(rate + rate / 2);
    for (std::size_t i = 0; i < input.l.size(); ++i)
        input.l[i] = static_cast<float>(.25 * std::sin(rig::kTwoPi * hz / rate * static_cast<double>(i)));
    input.r = input.l;
    for (int factor : xd::kQualityFactors) {
        const auto out = rig::play(p, input, rate, factor);
        double power = 0., dc = 0.;
        std::array<std::complex<double>, rate / 2 / hz> components{};
        for (int i = 0; i < rate; ++i) {
            const double y = out.l[static_cast<std::size_t>(rate / 2 + i)];
            power += y * y;
            dc += y;
            const auto phase = std::polar(1., rig::kTwoPi * hz / rate * i);
            auto z = phase;
            for (auto& component : components) {
                component += y * z;
                z *= phase;
            }
        }
        const double ac = power / rate - (dc / rate) * (dc / rate);
        double harmonic = 0.;
        for (const auto& component : components)
            harmonic += 2. * std::norm(component / static_cast<double>(rate));
        const double spurDb = 10. * std::log10(std::max(1.e-15, 1. - harmonic / ac));
        CAPTURE(factor, ac, spurDb);
        CHECK(ac > .0005);
        CHECK(spurDb < (factor == 2 ? -42. : -60.));
    }
}

TEST_CASE("Entering a straight Draw curve during a held signal introduces no false sweep", "[engine][transfer]") {
    auto p = rig::still();
    p[P::drive] = 0;
    p[P::edge] = 1;
    rig::Stereo input(4800);
    std::fill(input.l.begin(), input.l.end(), .62f);
    std::fill(input.r.begin(), input.r.end(), .49f);
    for (int factor : xd::kQualityFactors) {
        CAPTURE(factor);
        p[P::shape] = static_cast<float>(xd::Shape::classic);
        auto a = rig::makeEngine(48000, factor);
        auto b = rig::makeEngine(48000, factor);
        rig::play(*a, p, input);
        rig::play(*b, p, input);
        const auto held = rig::play(*a, p, input);
        p[P::shape] = static_cast<float>(xd::Shape::draw);
        CHECK(peakDiff(held, rig::play(*b, p, input)) < 2.e-7);
    }
}
