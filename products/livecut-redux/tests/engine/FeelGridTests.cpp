// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/BreakFeel.h"
#include "engine/FeelGrid.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <limits>

using namespace livecut::engine;
using Catch::Matchers::WithinAbs;

namespace {
// Clicks `errors` beats off each sixteenth that isn't NaN, for `bars` bars of four beats at 120 BPM.
constexpr std::int64_t kBar = 11;
constexpr double kRest = std::numeric_limits<double>::quiet_NaN();
using Errors = std::array<double, 16>;
std::unique_ptr<BreakFeel> heard(const Errors& errors, int bars = 3) {
    auto feel = std::make_unique<BreakFeel>();
    feel->prepare(48000);
    constexpr double perBeat = 24000;
    const auto length = static_cast<std::int64_t>(4 * perBeat);
    for (std::int64_t i = 0; i < bars * length; ++i) {
        float x = 0;
        for (std::size_t s = 0; s < errors.size(); ++s) {
            if (std::isnan(errors[s]))
                continue;
            const auto at = std::lround((.25 * static_cast<double>(s) + errors[s]) * perBeat);
            const auto age = ((i - at) % length + length) % length;
            if (age < 1200)
                x += .5f * static_cast<float>(std::exp(-static_cast<double>(age) / 240) *
                                              std::cos(.9 * static_cast<double>(age)));
        }
        feel->process({x, x}, i, static_cast<double>(i % length) / perBeat, 16);
    }
    return feel;
}
constexpr Errors kLaidBack{0, .03, .06, .02, .025, kRest, .07, -.02, -.015, .03, kRest, kRest, .02, .01, .055, .04};
} // namespace

TEST_CASE("The break's own timing is measured on each sixteenth it plays", "[feelgrid]") {
    const auto feel = heard(kLaidBack);
    for (std::size_t s = 1; s < kLaidBack.size(); ++s) {
        CAPTURE(s);
        REQUIRE(feel->timing().heard[s] == !std::isnan(kLaidBack[s]));
        if (feel->timing().heard[s])
            CHECK_THAT(feel->timing().late[s], WithinAbs(kLaidBack[s], .002)); // a millisecond at 120 BPM
    }
}

TEST_CASE("A hit halfway between two sixteenths teaches neither", "[feelgrid]") {
    Errors errors;
    errors.fill(kRest);
    errors[0] = 0;
    errors[5] = .12; // near enough halfway to the next
    const auto feel = heard(errors);
    CHECK_FALSE(feel->timing().heard[5]);
}

TEST_CASE("A place the break stops playing is forgotten after eight empty bars", "[feelgrid]") {
    BreakFeel feel;
    feel.prepare(48000);
    constexpr int beat = 24000, bar = 4 * beat;
    std::int64_t at = 0;
    const auto plays = [&](int bars, bool offBeat) {
        for (int i = 0; i < bars * bar; ++i, ++at) {
            const int step = i % (beat / 4), place = i % bar / (beat / 4);
            const bool struck = place == 0 || (offBeat && place == 6);
            const auto x =
                struck && step < 2400 ? static_cast<float>(.5 * std::exp(-step / 420.) * std::cos(.7 * step)) : 0.f;
            feel.process({x, x}, at, static_cast<double>(i % bar) / beat, 16);
        }
    };
    plays(2, true);
    REQUIRE(feel.timing().heard[6]);
    plays(7, false);
    CHECK(feel.timing().heard[6]);
    plays(2, false);
    CHECK_FALSE(feel.timing().heard[6]);
    CHECK(feel.timing().heard[0]);
}

TEST_CASE("Groove at 100% plays and reads each place where the break has it, whatever the Swing", "[feelgrid]") {
    const auto feel = heard(kLaidBack);
    const double swing = GENERATE(50., 66., 75.);
    FeelGrid grid;
    grid.set({swing, 1, {}}, feel->timing(), 4, kBar);
    REQUIRE(grid.bent());
    for (std::size_t s = 1; s < kLaidBack.size(); ++s)
        if (feel->timing().heard[s]) {
            CAPTURE(swing, s);
            const double at = .25 * static_cast<double>(s);
            CHECK_THAT(grid.playedAt(at, 0), WithinAbs(at + feel->timing().late[s], 1e-12));
            CHECK_THAT(grid.readAt(at), WithinAbs(at + feel->timing().late[s], 1e-12));
        }
    CHECK(grid.playedAt(0, 0) == 0);
    CHECK(grid.playedAt(4, 0) == 4);
}

TEST_CASE("With Groove and Humanise off, or nothing heard yet, the grid is Swing's to the bit", "[feelgrid]") {
    const double swing = GENERATE(50., 58., 75.), beats = GENERATE(.5, 1.5, 3.5, 4.);
    const bool silent = GENERATE(false, true);
    const auto feel = silent ? std::make_unique<BreakFeel>() : heard(kLaidBack);
    FeelGrid grid;
    grid.set({swing, silent ? 1. : 0., {}}, feel->timing(), beats, kBar);
    CHECK_FALSE(grid.bent());
    CHECK(grid.warps(beats) == (swing > 50 && beats >= 1));
    for (double at = 0; at <= beats; at += .0137) {
        CHECK(grid.playedAt(at, 3) == *SwingGrid::toPhysical(at, beats, swing));
        CHECK(grid.placeAt(at, 3) == *SwingGrid::toLogical(at, beats, swing));
        CHECK(grid.readAt(at) == at);
    }
}

TEST_CASE("Places stay in order, invert exactly and are never played before they are read", "[feelgrid]") {
    // Neighbours pushed together as far as a hit may be from its step, and any of them missing.
    Errors worst;
    for (std::size_t s = 0; s < worst.size(); ++s)
        worst[s] = s % 5 == 3 ? kRest : s == 0 ? 0 : s % 2 == 0 ? .11 : -.11;
    const auto feel = heard(GENERATE_COPY(worst, kLaidBack));
    const double swing = GENERATE(50., 75.), groove = GENERATE(0., .4, 1.), human = GENERATE(0., 1.);
    const double beats = GENERATE(1., 3.5, 4., 5., 7.);
    FeelGrid grid;
    grid.set({swing, groove, {human, 7}}, feel->timing(), beats, kBar);
    CAPTURE(swing, groove, human, beats);
    int wrong = 0;
    double before = -1;
    for (int i = 0; i <= 4000; ++i) {
        const double at = beats * i / 4000, plays = grid.playedAt(at, 11);
        wrong += plays <= before || plays < grid.readAt(at) - 1e-12 || plays > beats;
        wrong += std::abs(grid.placeAt(plays, 11) - at) > 1e-9;
        before = plays;
    }
    CHECK(wrong == 0);
    CHECK(grid.playedAt(beats, 11) == beats);
}

TEST_CASE("Humanise moves every place but the bar line, a little, and the same way for the same seed", "[feelgrid]") {
    const lc::BreakTiming silent{};
    const auto delays = [&](double amount, std::uint32_t seed, std::int64_t bar) {
        FeelGrid grid;
        grid.set({50, 0, {amount, seed}}, silent, 4, kBar);
        std::array<double, 15> out{};
        for (std::size_t i = 0; i < out.size(); ++i)
            out[i] = grid.playedAt(.25 * static_cast<double>(i + 1), bar) - .25 * static_cast<double>(i + 1);
        return out;
    };
    const auto one = delays(1, 3, 20);
    CHECK(one == delays(1, 3, 20));
    CHECK(one != delays(1, 4, 20));
    CHECK(one != delays(1, 3, 21));
    for (const double delay : one) {
        CHECK(delay >= 0);
        CHECK(delay <= Humanise::kDelayBeats);
    }
    const auto [least, most] = std::ranges::minmax(one);
    CHECK(most - least > .4 * Humanise::kDelayBeats);
    const auto half = delays(.5, 3, 20);
    for (std::size_t i = 0; i < one.size(); ++i)
        CHECK_THAT(half[i], WithinAbs(.5 * one[i], 1e-12));
    const Humanise human{1, 3};
    double quietest = 1;
    for (std::uint64_t cut = 0; cut < 64; ++cut) {
        CHECK(human.gain(5, cut) == human.gain(5, cut));
        CHECK(human.gain(5, cut) <= 1);
        quietest = std::min(quietest, static_cast<double>(human.gain(5, cut)));
    }
    CHECK(quietest >= 1 - Humanise::kLevel);
    CHECK(quietest < 1 - .8 * Humanise::kLevel);
    CHECK(Humanise{0, 3}.gain(5, 9) == 1);
}
