// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/mutate.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

namespace {

using hba::core::Level;
using hba::core::MutateSlot;

// Two values, a five-way choice, a switch and a value no Mutate may touch.
constexpr std::array<MutateSlot, 5> kSlots{{
    {0.5f, 0.4f, 0},
    {0.02f, 0.3f, 0},
    {0.5f, 0.6f, 5},
    {1.0f, 0.5f, 2},
    {0.7f, 0.0f, 0},
}};

std::vector<float> sine(double amplitude, double hz, double rate, std::size_t frames) {
    std::vector<float> out(frames);
    for (std::size_t i = 0; i < frames; ++i)
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / rate));
    return out;
}

} // namespace

TEST_CASE("A Mutate draw is the same for the same seed and moves only what is marked, within its reach",
          "[core][mutate]") {
    const auto a = hba::core::drawMutation(kSlots, 1.0f, 42u);
    CHECK(a == hba::core::drawMutation(kSlots, 1.0f, 42u));
    CHECK(a != hba::core::drawMutation(kSlots, 1.0f, 43u));
    for (std::uint32_t seed = 0; seed < 2000; ++seed) {
        for (const float amount : hba::core::kMutateAmounts) {
            const auto drawn = hba::core::drawMutation(kSlots, amount, seed);
            REQUIRE(drawn.size() == kSlots.size());
            for (std::size_t i = 0; i < kSlots.size(); ++i) {
                CAPTURE(seed, amount, i);
                REQUIRE(drawn[i] >= 0.0f);
                REQUIRE(drawn[i] <= 1.0f);
                if (kSlots[i].steps >= 2) {
                    const float scaled = drawn[i] * static_cast<float>(kSlots[i].steps - 1);
                    REQUIRE(std::abs(scaled - std::round(scaled)) < 1.0e-5f); // a step, not between two
                } else {
                    REQUIRE(std::abs(drawn[i] - kSlots[i].position) <= kSlots[i].share * amount + 1.0e-6f);
                }
            }
            REQUIRE(drawn[4] == kSlots[4].position);
        }
    }
    const auto still = hba::core::drawMutation(kSlots, 0.0f, 7u);
    for (std::size_t i = 0; i < kSlots.size(); ++i)
        CHECK(still[i] == kSlots[i].position);
}

TEST_CASE("A choice is picked anew as often as its share and the amount say, and never to where it was",
          "[core][mutate]") {
    int changed = 0, total = 0;
    std::array<int, 5> landed{};
    for (std::uint32_t seed = 0; seed < 20000; ++seed) {
        const auto drawn = hba::core::drawMutation(kSlots, 0.5f, seed);
        const int index = static_cast<int>(std::lround(drawn[2] * 4.0f));
        ++landed[static_cast<std::size_t>(index)];
        changed += index != 2 ? 1 : 0;
        ++total;
    }
    // 0.6 share at half amount: 30 % of presses pick anew, spread over the other four steps.
    CHECK(static_cast<double>(changed) / total == Catch::Approx(0.3).margin(0.01));
    for (const int i : {0, 1, 3, 4})
        CHECK(static_cast<double>(landed[static_cast<std::size_t>(i)]) / changed == Catch::Approx(0.25).margin(0.02));
}

TEST_CASE("A value at the end of its travel moves back into it rather than piling up there", "[core][mutate]") {
    int atEnd = 0;
    for (std::uint32_t seed = 0; seed < 5000; ++seed) {
        const auto drawn = hba::core::drawMutation(kSlots, 1.0f, seed);
        atEnd += drawn[1] <= 0.0f ? 1 : 0;
        CHECK(drawn[1] <= 0.02f + 0.3f);
    }
    CHECK(atEnd < 5);
}

TEST_CASE("Level reads RMS, sample peak and the loudest 100 ms of a render", "[core][mutate]") {
    constexpr double kRate = 48000.0;
    const auto tone = sine(0.5, 997.0, kRate, 48000);
    const Level level = hba::core::measureLevel(tone, tone, kRate);
    CHECK(level.peakDb == Catch::Approx(20.0 * std::log10(0.5)).margin(0.01));
    CHECK(level.rmsDb == Catch::Approx(20.0 * std::log10(0.5 / std::sqrt(2.0))).margin(0.01));
    CHECK(level.loudestDb == Catch::Approx(level.rmsDb).margin(0.05));

    // A 100 ms burst in a second of silence: quiet over the whole, as loud as the tone over its loudest 100 ms.
    std::vector<float> burst(48000, 0.0f);
    std::copy_n(tone.begin(), 4800, burst.begin() + 24000);
    const Level hit = hba::core::measureLevel(burst, burst, kRate);
    CHECK(hit.loudestDb == Catch::Approx(level.rmsDb).margin(0.1));
    CHECK(hit.rmsDb == Catch::Approx(level.rmsDb - 10.0).margin(0.1));

    std::vector<float> interleaved;
    for (const float s : tone) {
        interleaved.push_back(s);
        interleaved.push_back(s);
    }
    CHECK(hba::core::measureLevel(interleaved, kRate).rmsDb == Catch::Approx(level.rmsDb));
    const Level silent = hba::core::measureLevel(std::vector<float>(480, 0.0f), std::vector<float>(480, 0.0f), kRate);
    CHECK(silent.rmsDb <= -200.0f);

    std::vector<float> badL(4800, 0.1f), badR(4800, 0.1f);
    badR[123] = NAN;
    const Level bad = hba::core::measureLevel(badL, badR, 48000.0);
    CHECK_FALSE(std::isfinite(bad.rmsDb));
    CHECK_FALSE(std::isfinite(bad.peakDb));
    CHECK_FALSE(std::isfinite(bad.loudestDb));
    CHECK_FALSE(hba::core::withinLevel({-18.0f, -6.0f, -15.0f}, bad));
}

TEST_CASE("The level limit lets a variation be 3 dB louder at most and 9 dB quieter at most", "[core][mutate]") {
    const Level before{-18.0f, -6.0f, -15.0f};
    CHECK(hba::core::withinLevel(before, before));
    CHECK(hba::core::withinLevel(before, {-15.0f, -3.0f, -12.0f}));
    CHECK_FALSE(hba::core::withinLevel(before, {-14.9f, -6.0f, -15.0f}));
    CHECK_FALSE(hba::core::withinLevel(before, {-18.0f, -2.9f, -15.0f}));
    CHECK_FALSE(hba::core::withinLevel(before, {-18.0f, -6.0f, -11.9f}));
    CHECK(hba::core::withinLevel(before, {-27.0f, -20.0f, -24.0f}));
    CHECK_FALSE(hba::core::withinLevel(before, {-27.1f, -20.0f, -24.0f}));
    CHECK_FALSE(hba::core::withinLevel(before, {NAN, -6.0f, -15.0f}));
}

TEST_CASE("A Mutate that would jump the level is drawn back until it does not, or not made", "[core][mutate]") {
    // A sound whose level follows the first value: 0 dB RMS change per 0.1 of travel above 0.5 is 4 dB.
    const auto levelOf = [](std::span<const float> at) -> std::optional<Level> {
        const float db = -18.0f + 40.0f * std::max(0.0f, at[0] - 0.5f) - 40.0f * std::max(0.0f, 0.5f - at[0]);
        return Level{db, db + 12.0f, db + 3.0f};
    };
    const Level before = *levelOf(std::array<float, 1>{0.5f});
    const std::array<MutateSlot, 1> one{{{0.5f, 1.0f, 0}}};
    int made = 0, drawnBack = 0;
    for (std::uint32_t seed = 0; seed < 500; ++seed) {
        const auto drawn = hba::core::drawMutation(one, 1.0f, seed);
        const auto kept = hba::core::mutateWithinLevel(one, 1.0f, seed, levelOf);
        if (!kept)
            continue;
        ++made;
        CAPTURE(seed);
        REQUIRE(hba::core::withinLevel(before, *levelOf(*kept)));
        // Drawn back along the line it was drawn on, never past it.
        REQUIRE(std::abs((*kept)[0] - 0.5f) <= std::abs(drawn[0] - 0.5f) + 1.0e-6f);
        REQUIRE(((*kept)[0] - 0.5f) * (drawn[0] - 0.5f) >= 0.0f);
        drawnBack += (*kept)[0] != drawn[0] ? 1 : 0;
    }
    CHECK(made > 450);
    CHECK(drawnBack > 100);

    // Nothing to measure against: made as drawn.
    const auto unmeasured = [](std::span<const float>) -> std::optional<Level> { return std::nullopt; };
    CHECK(hba::core::mutateWithinLevel(one, 1.0f, 3u, unmeasured) == hba::core::drawMutation(one, 1.0f, 3u));

    // Every pull-back too loud: no Mutate.
    const auto wild = [](std::span<const float> at) -> std::optional<Level> {
        const float db = at[0] == 0.5f ? -18.0f : 0.0f;
        return Level{db, db, db};
    };
    CHECK_FALSE(hba::core::mutateWithinLevel(one, 1.0f, 3u, wild));

    // Nothing marked: nothing to do, and nothing rendered.
    int renders = 0;
    const std::array<MutateSlot, 1> fixed{{{0.5f, 0.0f, 0}}};
    CHECK_FALSE(hba::core::mutateWithinLevel(fixed, 1.0f, 3u, [&](std::span<const float>) -> std::optional<Level> {
        ++renders;
        return Level{};
    }));
    CHECK(renders == 0);
}

TEST_CASE("A choice drawn back is put back whole, and the values with it move part of the way", "[core][mutate]") {
    const std::array<MutateSlot, 2> slots{{{0.5f, 1.0f, 0}, {0.0f, 1.0f, 3}}};
    const std::vector<float> drawn{0.9f, 1.0f};
    const auto half = hba::core::pullBack(slots, drawn, 0.5f);
    CHECK(half[0] == Catch::Approx(0.7f));
    CHECK(half[1] == 0.0f);
    CHECK(hba::core::pullBack(slots, drawn, 1.0f) == drawn);
}
