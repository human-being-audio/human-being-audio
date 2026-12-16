// SPDX-License-Identifier: AGPL-3.0-or-later
#include <kd/kit_selector.h>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <vector>

namespace {
using Selector = kd::KitSelector;
using Pads = Selector::Pads;
using Locks = Selector::Locks;
constexpr auto X = SIZE_MAX;
constexpr Pads empty{X, X, X, X, X, X};

kd::Scores hit(std::size_t role, float score, std::size_t other = X, float runnerUp = 0) {
    kd::Scores p{};
    const float rest = (1 - score - runnerUp) / (other == X ? 16.f : 15.f);
    p.fill(std::round(rest * 1.e6f) / 1.e6f);
    p[role] = score;
    if (other != X)
        p[other] = runnerUp;
    return p;
}

// All three cases from kindred.kit_selector.v22.1 sampler_golden_vectors.json.
// IDs are the stable indices in the library. In the tie case tie_a precedes tie_b.
void golden(const std::vector<kd::Scores>& file, bool smooth, Pads a, Pads b, const Pads& initial = empty,
            const Locks& locked = {}) {
    auto library = file;
    if (smooth)
        for (auto& p : library) {
            for (auto& x : p)
                x = .92f * x + .08f / 17;
            const float sum = std::accumulate(p.begin(), p.end(), 0.f);
            for (auto& x : p)
                x /= sum;
        }
    Selector selector;
    const kd::Tone tone{};
    selector.build(file.size(), [&](std::size_t i) { return Selector::Clip{file[i], library[i], tone}; });
    auto kit = selector.first(initial, locked);
    REQUIRE(kit == a);
    Selector::Cycle cycle;
    std::uint64_t rng = 22001;
    for (const auto& expected : {b, a, b}) {
        kit = selector.reroll(kit, locked, cycle, rng);
        CHECK(kit == expected);
    }
}
} // namespace

TEST_CASE("The six drum roles follow the selector's complete, sparse and locked reference kits") {
    golden({hit(0, .94f, 5, .03f), hit(0, .88f, 5, .06f), hit(0, .36f, 5, .32f), hit(1, .92f, 2, .04f),
            hit(1, .84f, 2, .08f), hit(2, .81f, 1, .12f), hit(2, .39f, 1, .35f), hit(3, .91f, 4, .04f),
            hit(3, .86f, 4, .07f), hit(4, .85f, 6, .08f), hit(6, .8f, 4, .14f), hit(5, .82f, 0, .11f),
            hit(7, .90f, 0, .04f)},
           true, {0, 3, 5, 7, 9, 11}, {1, 4, 5, 8, 9, 11});
    golden({hit(0, .93f, 5, .03f), hit(1, .91f, 2, .04f), hit(3, .89f, 4, .05f), hit(4, .82f, 6, .1f),
            hit(2, .41f, 1, .38f), hit(6, .78f, 4, .14f)},
           false, {0, 1, X, 2, 3, X}, {0, 1, X, 2, 3, X});
    golden({hit(0, .85f), hit(0, .85f), hit(1, .88f), hit(1, .95f)}, false, {0, 2, X, X, X, X}, {1, 2, X, X, X, X},
           {X, 2, X, X, X, X}, {false, true});
}

TEST_CASE("The native tone penalty and weighted draw follow the seven-kick reference through cycle resets") {
    Selector selector;
    std::array<kd::Scores, 7> scores{};
    std::array<kd::Tone, 7> tones{};
    for (std::size_t i = 0; i < scores.size(); ++i) {
        const float confidence = .95f - .05f * static_cast<float>(i);
        scores[i][0] = confidence;
        scores[i][6] = 1 - confidence;
        tones[i][i < 3 ? 0 : i] = 1;
    }
    selector.build(scores.size(), [&](std::size_t i) { return Selector::Clip{scores[i], scores[i], tones[i]}; });
    auto kit = selector.first(empty, {});
    REQUIRE(kit[0] == 0);
    std::uint64_t rng = 22001;
    Selector::Cycle cycle;
    // kd::v22::CachedKitIndex with these seven records and this SplitMix64 seed.
    for (std::size_t expected : std::array<std::size_t, 19>{1, 3, 5, 4, 6, 2, 5, 0, 6, 3, 4, 1, 0, 3, 2, 4, 6, 5, 0}) {
        kit = selector.reroll(kit, {}, cycle, rng);
        CHECK(kit[0] == expected);
    }
}

TEST_CASE("The blended winner competes with all 17 classes and weak alternatives cannot displace a pad") {
    // A file-level kick survives its library's bass vote. An even stronger bass
    // vote wins over the file's snare. A tom at .48 falls below the relative floor.
    const std::array file{hit(0, .95f, 7, .04f), hit(1, .55f, 7, .44f), hit(6, .8f),
                          hit(5, .94f),          hit(5, .48f),          hit(0, .35f)};
    const std::array library{hit(7, .97f, 0, .02f), hit(7, .99f), hit(2, .95f),
                             hit(5, .94f),          hit(5, .48f), hit(0, .35f)};
    const kd::Tone tone{};
    Selector selector;
    selector.build(file.size(), [&](std::size_t i) { return Selector::Clip{file[i], library[i], tone}; });
    const auto kit = selector.first(empty, {});
    CHECK(kit == Pads{0, X, X, X, X, 3});
    for (std::size_t i = 0; i < kit.size(); ++i)
        CHECK_FALSE(selector.canChange(kit, i));
    Selector::Cycle cycle;
    std::uint64_t rng = 7;
    CHECK(selector.reroll(kit, {}, cycle, rng) == kit);
    CHECK(cycle == Selector::Cycle{});
    CHECK(rng == 7);
}

TEST_CASE("Hand-placed hits reserve their identities even on a different unlocked pad") {
    const std::array scores{hit(0, .95f), hit(0, .92f), hit(1, .89f), hit(1, .87f), hit(2, .35f), hit(8, .87f)};
    const kd::Tone tone{};
    Selector selector;
    selector.build(scores.size(), [&](std::size_t i) { return Selector::Clip{scores[i], scores[i], tone}; });
    const Pads partial{X, X, 5, X, X, 0};
    CHECK(selector.first(partial, {false, true}) == Pads{1, X, 5, X, X, 0});
    const auto kit = selector.first(partial, {});
    REQUIRE(kit == Pads{1, 2, 5, X, X, 0});
    CHECK_FALSE(selector.canChange(kit, 0));
    CHECK(selector.canChange(kit, 1));
    CHECK_FALSE(selector.canChange(kit, 2));
    CHECK_FALSE(selector.canChange(kit, 5));
    CHECK_FALSE(selector.canChange(empty, 1));
    CHECK_FALSE(selector.canChange(kit, X));
    std::uint64_t rng = 10;
    Selector::Cycle cycle;
    CHECK(selector.reroll(kit, {false, true}, cycle, rng) == kit);
    CHECK(selector.reroll(kit, {}, cycle, rng) == Pads{1, 3, 5, X, X, 0});
    // Replacing our library must also retire every cached alternative.
    selector.build(0, [&](std::size_t i) { return Selector::Clip{scores[i], scores[i], tone}; });
    CHECK(selector.first(empty, {}) == empty);
    CHECK(selector.reroll(kit, {}, cycle, rng) == kit);
}

TEST_CASE("A single swap and a whole kit share bounded cycles and never repeat the current sound") {
    constexpr std::array<std::size_t, 6> caps{20, 20, 18, 18, 16, 20};
    std::array<kd::Scores, 6> scores{};
    for (std::size_t i = 0; i < caps.size(); ++i)
        scores[i] = hit(i, .91f);
    const kd::Tone tone{};
    Selector selector;
    selector.build(600, [&](std::size_t i) { return Selector::Clip{scores[i % 6], scores[i % 6], tone}; });
    auto kit = selector.first(empty, {});
    REQUIRE(kit == Pads{0, 1, 2, 3, 4, 5});
    Selector::Cycle cycle;
    std::uint64_t rng = 999;
    std::array<std::array<bool, 20>, 6> seen{};
    std::array<std::size_t, 6> count{};
    for (std::size_t i = 0; i < seen.size(); ++i)
        seen[i][0] = true;
    for (int roll = 0; roll < 64; ++roll) {
        Locks fixed{};
        if (roll % 2 == 0) {
            fixed.fill(true);
            fixed[1] = false;
        }
        const auto before = kit;
        kit = selector.reroll(kit, fixed, cycle, rng);
        for (std::size_t i = 0; i < kit.size(); ++i) {
            CAPTURE(roll, i);
            if (fixed[i]) {
                CHECK(kit[i] == before[i]);
                continue;
            }
            CHECK(kit[i] != before[i]);
            REQUIRE(kit[i] % 6 == i);
            REQUIRE(kit[i] / 6 < caps[i]);
            if (++count[i] < caps[i]) {
                CHECK_FALSE(seen[i][kit[i] / 6]);
                seen[i][kit[i] / 6] = true;
            }
        }
    }
}
