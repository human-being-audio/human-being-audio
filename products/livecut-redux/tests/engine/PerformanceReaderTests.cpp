// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/PerformanceReader.h"
#include "engine/AllocationCounter.h"
#include <catch2/catch_test_macros.hpp>
#include <complex>
#include <numbers>

using namespace livecut::engine;

namespace {
PerformanceMove gesture(Gesture mode, float x, float y) {
    PerformanceMove p{};
    p.active = true;
    p.mode = mode;
    p.x = x;
    p.y = y;
    return p;
}
} // namespace

TEST_CASE("Performance stretching sustains the pitched body and never repeats the stick", "[performance][reader]") {
    PerformanceReader reader;
    constexpr int rate = 48000, beat = rate / 2;
    reader.prepare(rate);
    const auto move = gesture(Gesture::stretch, .25f, .5f);
    double original = 0, stretched = 0;
    std::complex<double> tone{};
    double power = 0;
    for (int i = 0; i < beat; ++i) {
        const double phase = 2 * std::numbers::pi * 443 * i / rate;
        const float x = i < 280 ? .8f : static_cast<float>(.5 * std::sin(phase) * std::exp(-i / (rate * .060)));
        const auto y = reader.process({x, -x}, move, i, beat);
        REQUIRE(y.left == -y.right);
        if (i < 920)
            REQUIRE(y.left == x);
        if (i >= 6000 && i < 8400) {
            original += x * x;
            stretched += y.left * y.left;
        }
        if (i >= 6000 && i < 14000) {
            REQUIRE(std::abs(y.left) < .55);
            tone += static_cast<double>(y.left) * std::polar(1., phase);
            power += y.left * y.left;
        }
    }
    CHECK(stretched > 9 * original);
    CHECK(2 * std::norm(tone) / (8000 * power) > .82);
}

TEST_CASE("Performance returns to a new syncopated hit at its original pitch", "[performance][reader]") {
    PerformanceReader reader;
    reader.prepare(48000);
    const auto move = gesture(Gesture::stretch, .1f, 1);
    constexpr int hit = 7101;
    for (int i = 0; i < 12000; i++) {
        const float x = i < hit ? .1f * static_cast<float>(std::sin(i * .13)) : i < hit + 96 ? .7f : 0.f;
        const auto out = reader.process({x, x}, move, i, 12000);
        if (i >= hit)
            REQUIRE(out.left == x);
    }
}

TEST_CASE("Beat figures leave clean beats unchanged, have distinct sounds and never replay a previous transport",
          "[performance][reader][allocation]") {
    PerformanceReader reader;
    constexpr int n = 4000;
    reader.prepare(8000);
    std::array<double, 10> sums{};
    for (std::size_t j = 0; j < sums.size(); ++j) {
        const auto move = gesture(static_cast<Gesture>(j + 1), .64f, .68f);
        CAPTURE(j);
        double difference = 0;
        bool clean = true;
        bool silent = true;
        reader.reset();
        std::size_t allocated = 0;
        {
            testing::AllocationCounter counter;
            for (int i = 0; i < 5 * n; i++) {
                const int age = i % n;
                auto m = move;
                m.active = i >= 4 * n;
                const float x = static_cast<float>(std::sin(i * .21) * std::exp(-age / 2500.) * .4);
                const auto y = reader.process({x, -x}, m, age, n);
                if (m.active) {
                    difference += std::abs(y.left - x);
                    sums[j] += std::abs(y.left);
                } else if (x != y.left || -x != y.right)
                    clean = false;
            }
            reader.reset();
            for (int i = 0; i < n; i++) {
                const auto y = reader.process({}, move, i, n);
                if (y.left != 0 || y.right != 0)
                    silent = false;
            }
            allocated = counter.count();
        }
        CHECK(clean);
        CHECK(silent);
        CHECK(allocated == 0);
        CHECK(difference > 1);
        for (std::size_t k = 0; k < j; k++)
            CHECK(std::abs(sums[j] - sums[k]) > .01);
    }
}

TEST_CASE("Stretch keeps the fundamental even when a kick cycle spans several overlaps", "[performance][reader]") {
    PerformanceReader reader;
    constexpr int rate = 48000, beat = rate / 2;
    reader.prepare(rate);
    for (const int frequency : {35, 50, 77, 110, 443}) {
        for (const float amount : {.25f, .5f, 1.f}) {
            reader.reset();
            const auto move = gesture(Gesture::stretch, .25f, amount);
            std::complex<double> tone{};
            double power = 0;
            for (int i = 0; i < beat; ++i) {
                const double phase = 2 * std::numbers::pi * frequency * i / rate;
                const float input = static_cast<float>(.5 * std::sin(phase));
                const auto y = reader.process({input, -input}, move, i, beat);
                if (i >= 2400 && i < beat - 600) {
                    tone += static_cast<double>(y.left) * std::polar(1., phase);
                    power += y.left * y.left;
                }
            }
            CAPTURE(frequency, amount);
            CHECK(2 * std::norm(tone) / ((beat - 3000) * power) > .9);
            CHECK(power > .1 * (beat - 3000));
        }
    }
}

TEST_CASE("Reply picks an earlier off-grid stick over a louder low hit and answers in time", "[performance][reader]") {
    PerformanceReader reader;
    constexpr int rate = 48000, n = rate / 2;
    reader.prepare(rate);
    auto m = gesture(Gesture::reply, .5f, 1.f);
    double stick = 0, kick = 0;
    for (int i = 0; i < 3 * n; ++i) {
        const int age = i % n;
        const int elapsed = i - n - 4451;
        const float left = elapsed >= 0 && elapsed < 4000
                               ? static_cast<float>(.36 * std::sin(.57 * elapsed) * std::exp(-elapsed / 1000.))
                               : 0;
        const float right = i >= 2 * n ? static_cast<float>(.78 * std::sin(.007 * age) * std::exp(-age / 2000.)) : 0;
        m.active = i >= 2 * n;
        const auto y = reader.process({left, right}, m, age, n);
        if (!m.active)
            continue;
        if (age <= n / 4 || age == n - 1)
            REQUIRE((y.left == left && y.right == right));
        if (age > n / 4 && age < n / 4 + 2400) {
            stick += y.left * y.left;
            kick += y.right * y.right;
        }
    }
    CHECK(stick > 10);
    CHECK(kick < .2);
}

TEST_CASE("Stretch starts with a late drum and releases a rising hat over a sustained body", "[performance][reader]") {
    PerformanceReader reader;
    constexpr int sampleRate = 48000;
    reader.prepare(sampleRate);
    const auto m = gesture(Gesture::stretch, .2f, .8f);
    constexpr int strike = 4500, hat = 15800;
    double original = 0, extended = 0;
    int changedAfterHat = 0;
    for (int i = 0; i < 24000; i++) {
        const int t = i - strike;
        const double hatLevel = std::clamp((i - hat) / 75., 0., 1.);
        const auto x =
            t < 0 ? 0.f : static_cast<float>((.01 + .15 * std::exp(-t / 2500.) + .12 * hatLevel) * std::sin(t * .82));
        const auto y = reader.process({x, x}, m, i, 24000);
        if (i < strike + 750)
            REQUIRE(x == y.left);
        if (i >= strike + 4800 && i < strike + 9000) {
            original += x * x;
            extended += y.left * y.left;
        }
        if (i > hat + 100 && y.left != x)
            ++changedAfterHat;
    }
    CHECK(extended > 5 * original);
    CHECK(changedAfterHat == 0);
}

TEST_CASE("Every performance pad corner returns to the grid through tempo changes and history wrap",
          "[performance][reader]") {
    PerformanceReader reader;
    for (const int rate : {8000, 44100, 96000}) {
        reader.prepare(rate);
        int clock = 0;
        for (int figure = 1; figure <= 10; ++figure) {
            for (int corner = 0; corner < 4; ++corner) {
                const int n = rate / 4;
                auto m = gesture(static_cast<Gesture>(figure), static_cast<float>(corner % 2),
                                 static_cast<float>(corner / 2));
                m.variant = corner % 3;
                m.end = true;
                CAPTURE(rate, figure, corner);
                double peak = 0;
                bool finite = true;
                for (int i = 0; i < n; ++i, ++clock) {
                    const auto x = static_cast<float>(std::sin(clock * .013) * .7);
                    const auto y = reader.process({x, -x}, m, i, i < n / 3 ? n + 120 : n);
                    if (i == 0 || i == n - 1)
                        CHECK((y.left == x && y.right == -x));
                    if (!std::isfinite(y.left) || !std::isfinite(y.right))
                        finite = false;
                    peak = std::max(peak, static_cast<double>(std::max(std::abs(y.left), std::abs(y.right))));
                }
                CHECK(finite);
                CHECK(peak < 1.0);
            }
        }
        const auto m = gesture(Gesture::loops, .3f, .5f);
        bool quiet = true;
        for (int i = rate / 8; i < rate / 4; ++i) {
            const auto y = reader.process({}, m, i, rate / 4);
            if (y.left != 0 || y.right != 0)
                quiet = false;
        }
        CHECK(quiet);
    }
}

TEST_CASE("Folded loops retain their source through the last repeat of an eight-second bar", "[performance][reader]") {
    PerformanceReader reader;
    reader.prepare(8000);
    auto m = gesture(Gesture::loops, 1, 1);
    constexpr int n = 16000;
    for (int i = 0; i < 5 * n; ++i) {
        m.active = i >= 4 * n;
        const float source = i < n ? .5f : 0;
        const auto y = reader.process({source, -source}, m, i % n, n);
        if (m.active && i % (n / 8) == n / 16)
            CHECK((y.left == .5f && y.right == -.5f));
    }
}

TEST_CASE("Flip lands intact borrowed stereo attacks on a new rhythm and keeps the downbeat", "[performance][reader]") {
    constexpr int n = 16000, offset = 159;
    const auto sample = [](int beat, int cell, int t) -> StereoFrame {
        if (t < 0 || t >= 1700)
            return {};
        const float body = static_cast<float>(std::exp(-t / 900.) * std::cos((.07 + .03 * cell) * t));
        return {(.2f + .08f * static_cast<float>(beat)) * body, (-.6f + .1f * static_cast<float>(cell)) * body};
    };
    for (const float reach : {0.f, .6f, 1.f}) {
        PerformanceReader reader;
        reader.prepare(48000);
        auto m = gesture(Gesture::flip, .58f, reach);
        const int donor = reach == 0 ? 3 : reach == 1 ? 0 : 1;
        int errors = 0;
        for (int i = 0; i < 5 * n; ++i) {
            const int age = i % n;
            m.active = i >= 4 * n;
            const auto input = sample(i / n, age / (n / 4), age % (n / 4) - offset);
            const auto y = reader.process(input, m, age, n);
            if (!m.active)
                continue;
            StereoFrame expected = input;
            if (age >= 3 * n / 8) {
                const int cell = age < 5 * n / 8 ? 2 : age < 7 * n / 8 ? 0 : 3;
                const int start = age < 5 * n / 8 ? 3 : age < 7 * n / 8 ? 5 : 7;
                expected = sample(donor, cell, age - start * n / 8);
            }
            if (y.left != expected.left || y.right != expected.right)
                ++errors;
        }
        CAPTURE(reach);
        CHECK(errors == 0);
    }
}

TEST_CASE("Flip never substitutes missing or silent history for a live drum", "[performance][reader]") {
    PerformanceReader reader;
    reader.prepare(48000);
    auto m = gesture(Gesture::flip, 1, 1);
    constexpr int n = 16000;
    for (int silence : {0, 4}) {
        reader.reset();
        int changed = 0;
        for (int i = 0; i < (silence + 1) * n; ++i) {
            const float x = i < silence * n ? 0.f : static_cast<float>(std::sin(i * .03) * .5);
            const auto y = reader.process({x, -x}, m, i % n, n);
            if (y.left != x || y.right != -x)
                ++changed;
        }
        CHECK(changed == 0);
    }
}

TEST_CASE("Flip changes rhythm across the pad and samples the track under an earlier loop", "[performance][reader]") {
    constexpr int n = 8000;
    const auto click = [](int cell, int t) { return t == 0 ? .1f * static_cast<float>(cell + 1) : 0.f; };
    // Each bit is one eighth of a beat. These are the new attacks, after
    // the clean head, on the five patterns across the pad.
    constexpr std::array masks{0x20, 0x44, 0xa8, 0x94, 0xac};
    for (std::size_t j = 0; j < masks.size(); ++j) {
        PerformanceReader reader;
        reader.prepare(16000);
        const auto loop = gesture(Gesture::loops, 1, 0);
        const auto flip = gesture(Gesture::flip, static_cast<float>(j) / 4, 0);
        int mask = 0;
        for (int i = 0; i < 3 * n; ++i) {
            const int age = i % n;
            const float x = i < n ? .9f : i < 2 * n ? click(age / (n / 4), age % (n / 4)) : 0;
            const auto y = reader.process({x, -x}, i < 2 * n ? loop : flip, age, n);
            if (i < 2 * n || y.left == 0)
                continue;
            REQUIRE(age % (n / 8) == 0);
            REQUIRE(y.left <= .4f);
            REQUIRE(y.right == -y.left);
            mask |= 1 << (age / (n / 8));
        }
        CAPTURE(j);
        CHECK(mask == masks[j]);
    }
}

TEST_CASE("Tape splices the unpitched strike back on the offbeat before braking the copy", "[performance][reader]") {
    PerformanceReader reader;
    constexpr int rate = 48000, beat = 16800;
    for (float brake : {0.f, .6f, 1.f}) {
        reader.prepare(rate);
        const auto move = gesture(Gesture::tape, .4f, brake);
        bool exact = true;
        double change = 0;
        for (int i = 0; i < beat; i++) {
            const auto age = i % (beat / 2);
            const float hit = static_cast<float>(.6 * std::cos(.124 * age) * std::exp(-age / 4800.));
            const float x = i < beat / 2 ? hit : 0.f;
            const auto out = reader.process({x, -x}, move, i, beat);
            if (age < 960)
                exact &= out.left == hit && out.right == -hit;
            if (i >= beat / 2 && age > 2400 && age < 6000)
                change += std::abs(out.left - hit);
        }
        CHECK(exact);
        CHECK((brake > 0 ? change > 10 : change == 0));
    }
}

TEST_CASE("A rest at the start of a Tape beat cannot erase its offbeat", "[performance][reader]") {
    PerformanceReader reader;
    reader.prepare(48000);
    const auto move = gesture(Gesture::tape, .42f, .55f);
    double error = 0;
    for (int i = 0; i < 18000; ++i) {
        const float x = i < 9000 ? 0.f : static_cast<float>(.6 * std::exp((9000 - i) / 1300.));
        const auto y = reader.process({x, -x}, move, i, 18000);
        error += std::abs(x - y.left) + std::abs(x + y.right);
    }
    CHECK(error == 0);
}
