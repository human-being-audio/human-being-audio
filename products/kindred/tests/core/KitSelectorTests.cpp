// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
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
constexpr Pads empty{X, X, X, X, X, X, X, X, X};
using Drums = std::array<std::size_t, 6>;
Drums drums(const Pads& kit) {
    Drums out{};
    std::copy_n(kit.begin(), out.size(), out.begin());
    return out;
}
// The reference vectors name the six drum pads and were drawn with the Flex pads empty; held here, the Flex pads
// cannot fall back onto the same drum sounds and the drum pads draw exactly as the reference does.
Locks drumsOnly(Locks locks = {}) {
    locks[6] = locks[7] = locks[8] = true;
    return locks;
}
// No sound may sit on two pads.
bool distinct(const Pads& kit) {
    for (std::size_t i = 0; i < kit.size(); ++i)
        if (kit[i] != X && std::count(kit.begin(), kit.end(), kit[i]) != 1)
            return false;
    return true;
}

kd::Scores hit(std::size_t role, float score, std::size_t other = X, float runnerUp = 0) {
    kd::Scores p{};
    const float rest = (1 - score - runnerUp) / (other == X ? 16.f : 15.f);
    p.fill(std::round(rest * 1.e6f) / 1.e6f);
    p[role] = score;
    if (other != X)
        p[other] = runnerUp;
    return p;
}

// All three cases from kindred.kit_selector.v22.1 sampler_golden_vectors.json, which name the six drum pads.
// IDs are the stable indices in the library. In the tie case tie_a precedes tie_b.
void golden(const std::vector<kd::Scores>& file, bool smooth, Drums a, Drums b, const Pads& initial = empty,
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
    auto kit = selector.first(initial, drumsOnly(locked));
    REQUIRE(drums(kit) == a);
    REQUIRE(distinct(kit));
    Selector::Cycle cycle;
    std::uint64_t rng = 22001;
    for (const auto& expected : {b, a, b}) {
        kit = selector.reroll(kit, drumsOnly(locked), cycle, rng);
        CHECK(drums(kit) == expected);
        CHECK(distinct(kit));
    }
}
} // namespace

TEST_CASE("The six drum roles follow the selector's complete, sparse and locked reference kits") {
    golden({hit(0, .94f, 5, .03f), hit(0, .88f, 5, .06f), hit(0, .36f, 5, .32f), hit(1, .92f, 2, .04f),
            hit(1, .84f, 2, .08f), hit(2, .81f, 1, .12f), hit(2, .39f, 1, .35f), hit(3, .91f, 4, .04f),
            hit(3, .86f, 4, .07f), hit(4, .85f, 6, .08f), hit(6, .8f, 4, .14f), hit(5, .82f, 0, .11f),
            hit(7, .90f, 0, .04f)},
           true, {0, 3, 5, 7, 9, 11}, {1, 4, 5, 8, 9, 11});
    // The one percussion hit there fills the first Flex pad.
    {
        std::vector<kd::Scores> file{hit(0, .94f, 5, .03f), hit(6, .8f, 4, .14f)};
        Selector selector;
        const kd::Tone tone{};
        selector.build(file.size(), [&](std::size_t i) { return Selector::Clip{file[i], file[i], tone}; });
        CHECK(selector.first(empty, {}) == Pads{0, X, X, X, X, X, 1, X, X});
    }
    golden({hit(0, .93f, 5, .03f), hit(1, .91f, 2, .04f), hit(3, .89f, 4, .05f), hit(4, .82f, 6, .1f),
            hit(2, .41f, 1, .38f), hit(6, .78f, 4, .14f)},
           false, {0, 1, X, 2, 3, X}, {0, 1, X, 2, 3, X});
    golden({hit(0, .85f), hit(0, .85f), hit(1, .88f), hit(1, .95f)}, false, {0, 2, X, X, X, X}, {1, 2, X, X, X, X},
           {X, 2, X, X, X, X, X, X, X}, {false, true});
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
    auto kit = selector.first(empty, drumsOnly());
    REQUIRE(kit[0] == 0);
    std::uint64_t rng = 22001;
    Selector::Cycle cycle;
    // kd::v22::CachedKitIndex with these seven records and this SplitMix64 seed.
    for (std::size_t expected : std::array<std::size_t, 19>{1, 3, 5, 4, 6, 2, 5, 0, 6, 3, 4, 1, 0, 3, 2, 4, 6, 5, 0}) {
        kit = selector.reroll(kit, drumsOnly(), cycle, rng);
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
    const auto kit = selector.first(empty, drumsOnly());
    CHECK(kit == Pads{0, X, X, X, X, 3, X, X, X});
    for (std::size_t i = 0; i < 6; ++i)
        CHECK_FALSE(selector.canChange(kit, i));
    Selector::Cycle cycle;
    std::uint64_t rng = 7;
    CHECK(selector.reroll(kit, drumsOnly(), cycle, rng) == kit);
    CHECK(cycle == Selector::Cycle{});
    CHECK(rng == 7);
}

TEST_CASE("Hand-placed hits reserve their identities even on a different unlocked pad") {
    const std::array scores{hit(0, .95f), hit(0, .92f), hit(1, .89f), hit(1, .87f), hit(2, .35f), hit(8, .87f)};
    const kd::Tone tone{};
    Selector selector;
    selector.build(scores.size(), [&](std::size_t i) { return Selector::Clip{scores[i], scores[i], tone}; });
    const Pads partial{X, X, 5, X, X, 0, X, X, X};
    CHECK(selector.first(partial, drumsOnly({false, true})) == Pads{1, X, 5, X, X, 0, X, X, X});
    const auto kit = selector.first(partial, drumsOnly());
    REQUIRE(kit == Pads{1, 2, 5, X, X, 0, X, X, X});
    CHECK_FALSE(selector.canChange(kit, 0));
    CHECK(selector.canChange(kit, 1));
    CHECK_FALSE(selector.canChange(kit, 2));
    CHECK_FALSE(selector.canChange(kit, 5));
    CHECK_FALSE(selector.canChange(empty, 1));
    CHECK_FALSE(selector.canChange(kit, X));
    std::uint64_t rng = 10;
    Selector::Cycle cycle;
    CHECK(selector.reroll(kit, drumsOnly({false, true}), cycle, rng) == kit);
    CHECK(selector.reroll(kit, drumsOnly(), cycle, rng) == Pads{1, 3, 5, X, X, 0, X, X, X});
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
    auto kit = selector.first(empty, drumsOnly());
    REQUIRE(kit == Pads{0, 1, 2, 3, 4, 5, X, X, X});
    Selector::Cycle cycle;
    std::uint64_t rng = 999;
    std::array<std::array<bool, 20>, 6> seen{};
    std::array<std::size_t, 6> count{};
    for (std::size_t i = 0; i < seen.size(); ++i)
        seen[i][0] = true;
    for (int roll = 0; roll < 64; ++roll) {
        Locks fixed = drumsOnly();
        if (roll % 2 == 0) {
            fixed.fill(true);
            fixed[1] = false;
        }
        const auto before = kit;
        kit = selector.reroll(kit, fixed, cycle, rng);
        CHECK(std::all_of(kit.begin() + 6, kit.end(), [](auto id) { return id == X; }));
        for (std::size_t i = 0; i < caps.size(); ++i) {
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

TEST_CASE("Flex pads draw their own family after the drum pads, which draw exactly as they would alone") {
    // Two kicks, two snares, six percussion hits and two bass notes.
    std::vector<kd::Scores> scores{hit(0, .95f), hit(0, .9f),  hit(1, .93f), hit(1, .9f), hit(6, .9f),  hit(6, .88f),
                                   hit(6, .86f), hit(6, .84f), hit(6, .82f), hit(6, .8f), hit(7, .91f), hit(7, .89f)};
    std::vector<kd::Tone> tones(scores.size());
    for (std::size_t i = 0; i < tones.size(); ++i)
        tones[i][i] = 1;
    Selector selector;
    selector.build(scores.size(), [&](std::size_t i) { return Selector::Clip{scores[i], scores[i], tones[i]}; });
    auto kit = selector.first(empty, {});
    CHECK(kit == Pads{0, 2, X, X, X, X, 4, 5, 6});
    Locks flexLocked{};
    flexLocked[6] = flexLocked[7] = flexLocked[8] = true;
    for (std::uint64_t seed : {1u, 22001u, 987654321u}) {
        CAPTURE(seed);
        auto together = seed, alone = seed;
        Selector::Cycle a, b;
        const auto all = selector.reroll(kit, {}, a, together);
        const auto drumsOnly = selector.reroll(kit, flexLocked, b, alone);
        CHECK(drums(all) == drums(drumsOnly));
        CHECK(distinct(all));
        for (std::size_t pad = 6; pad < 9; ++pad) {
            CHECK(all[pad] >= 4);
            CHECK(all[pad] <= 9);
        }
    }
    // A Flex pad set to Synth bass swaps only between the bass notes and starts a fresh cycle.
    auto families = Selector::kDefaultFamilies;
    families[8] = 7;
    kit[8] = 10;
    Selector::Cycle cycle;
    std::uint64_t rng = 5;
    Locks only{};
    only.fill(true);
    only[8] = false;
    REQUIRE(selector.canChange(kit, 8, families));
    for (int roll = 0; roll < 6; ++roll) {
        const auto next = selector.reroll(kit, only, cycle, rng, families);
        CHECK(next[8] == (kit[8] == 10 ? 11u : 10u));
        CHECK(cycle.family[8] == 7);
        kit = next;
    }
    // A family the selector does not know never draws.
    families[8] = static_cast<std::uint8_t>(kd::kRoles.size());
    CHECK_FALSE(selector.canChange(kit, 8, families));
    CHECK(selector.reroll(kit, only, cycle, rng, families) == kit);
    families[2] = 6;
    CHECK(selector.first(Pads{0, 2, X, X, X, X, 4, 5, 6}, {}, families)[2] == X);
}

TEST_CASE("A Flex pad in the kick family never repeats the kick pad and uses the support threshold") {
    // The second kick sits between the support and anchor floors: Flex may play it, the kick pad may not.
    std::vector<kd::Scores> scores{hit(0, .95f), hit(0, .58f), hit(0, .4f)};
    const kd::Tone tone{};
    Selector selector;
    selector.build(scores.size(), [&](std::size_t i) { return Selector::Clip{scores[i], scores[i], tone}; });
    auto families = Selector::kDefaultFamilies;
    families[6] = 0;
    const auto kit = selector.first(empty, {}, families);
    CHECK(kit == Pads{0, X, X, X, X, X, 1, X, X});
    CHECK_FALSE(selector.canChange(kit, 0, families));
    CHECK_FALSE(selector.canChange(kit, 6, families));
    const Pads swapped{1, X, X, X, X, X, 0, X, X};
    CHECK_FALSE(selector.canChange(swapped, 0, families));
    Selector::Cycle cycle;
    std::uint64_t rng = 3;
    CHECK(selector.reroll(swapped, {}, cycle, rng, families) == swapped);
}

TEST_CASE(
    "A Flex pad whose family has nothing to give falls back in order, seeded, and only an empty library leaves it "
    "empty") {
    // Three of each drum family and no percussion: the Flex pads spread over Kick, Snare and Clap.
    std::vector<kd::Scores> scores;
    for (std::size_t role = 0; role < 6; ++role)
        for (const float s : {.95f, .9f, .85f})
            scores.push_back(hit(role, s));
    std::vector<kd::Tone> tones(scores.size());
    for (std::size_t i = 0; i < tones.size(); ++i)
        tones[i][i] = 1;
    const auto build = [&](Selector& selector) {
        selector.build(scores.size(), [&](std::size_t i) { return Selector::Clip{scores[i], scores[i], tones[i]}; });
    };
    const auto roleOf = [](std::size_t id) { return id / 3; };
    Selector selector;
    build(selector);
    const auto first = selector.first(empty, {});
    CHECK(drums(first) == Drums{0, 3, 6, 9, 12, 15});
    CHECK(first[6] == 1);
    CHECK(first[7] == 4);
    CHECK(first[8] == 7);
    // The recipe's seeded draw: the same seed draws the same kit, every pad filled and no sound twice.
    const auto draw = [&](std::uint64_t seed) {
        Selector::Cycle cycle;
        auto kit = selector.first(empty, {});
        return selector.reroll(kit, {}, cycle, seed);
    };
    for (std::uint64_t seed : {1u, 22001u, 987654321u}) {
        CAPTURE(seed);
        const auto kit = draw(seed);
        CHECK(kit == draw(seed));
        CHECK(distinct(kit));
        CHECK(std::ranges::none_of(kit, [](std::size_t id) { return id == X; }));
        CHECK(roleOf(kit[6]) == 0);
        CHECK(roleOf(kit[7]) == 1);
        CHECK(roleOf(kit[8]) == 2);
    }

    // One percussion hit: the first Flex pad takes it; the next takes the first drum family no other Flex pad holds.
    scores.push_back(hit(6, .9f));
    tones.emplace_back();
    tones.back()[17] = 1;
    Selector withOne;
    build(withOne);
    const auto one = withOne.first(empty, {});
    CHECK(one[6] == 18);
    CHECK(roleOf(one[7]) == 0);
    CHECK(roleOf(one[8]) == 1);
    scores.pop_back();
    tones.pop_back();

    // Kicks and bass notes alone: a spare kick, then the bass notes, the only family left with something to give.
    {
        std::vector<kd::Scores> few{hit(0, .95f), hit(0, .9f), hit(7, .91f), hit(7, .89f), hit(7, .87f)};
        std::vector<kd::Tone> own(few.size());
        for (std::size_t i = 0; i < own.size(); ++i)
            own[i][i] = 1;
        Selector sparse;
        sparse.build(few.size(), [&](std::size_t i) { return Selector::Clip{few[i], few[i], own[i]}; });
        CHECK(sparse.first(empty, {}) == Pads{0, X, X, X, X, X, 1, 2, 3});
    }

    // Nothing in the library: nothing to draw.
    Selector none;
    none.build(0, [&](std::size_t i) { return Selector::Clip{scores[i], scores[i], tones[i]}; });
    CHECK(none.first(empty, {}) == empty);
}
