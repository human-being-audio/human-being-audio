// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/test/sweep.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

using namespace hba::core::test;

TEST_CASE("A sampled sweep plays its first value, and a whole one every value", "[core][sweep]") {
    CHECK(detail::sweep({24, 29, 35}, false) == std::vector<int>{24, 29, 35});
    CHECK(detail::sweep({24, 29, 35}, true) == std::vector<int>{24});
    CHECK(detail::sweep({false, true}, true) == std::vector<bool>{false});
    CHECK(detail::sweep({44100.0}, true) == std::vector<double>{44100.0});
}

TEST_CASE("A sampled counted sweep takes its step and its limit, and a whole one every case", "[core][sweep]") {
    STATIC_REQUIRE(detail::sweepStep(11, false) == 1);
    STATIC_REQUIRE(detail::sweepStep(11, true) == 11);
    STATIC_REQUIRE(detail::sweepLimit(3, false) == std::numeric_limits<int>::max());
    STATIC_REQUIRE(detail::sweepLimit(3, true) == 3);
}

TEST_CASE("HBA_TEST_DEPTH is quick, full or unset, and anything else fails the test that asked", "[core][sweep]") {
    CHECK(detail::depthFrom(std::nullopt) == Depth::full);
    CHECK(detail::depthFrom(std::string()) == Depth::full);
    CHECK(detail::depthFrom(std::string("full")) == Depth::full);
    CHECK(detail::depthFrom(std::string("quick")) == Depth::quick);
    CHECK_THROWS_WITH(detail::depthFrom(std::string("fast")), Catch::Matchers::ContainsSubstring("quick or full"));
    CHECK_THROWS_AS(detail::depthFrom(std::string("Quick")), std::invalid_argument);
}

TEST_CASE("Only pull requests can request quick sweeps in CI", "[core][sweep]") {
    CHECK(detail::depthFrom("quick", "pull_request") == Depth::quick);
    for (const auto* event : {"merge_group", "push", "schedule", "workflow_dispatch"}) {
        CHECK(detail::depthFrom("full", event) == Depth::full);
        CHECK(detail::depthFrom(std::nullopt, event) == Depth::full);
        CHECK_THROWS_WITH(detail::depthFrom("quick", event),
                          Catch::Matchers::ContainsSubstring("requires full sweeps"));
    }
}

// The modules' own tests run at either depth, so each sweep is held to the depth this run asked for.
TEST_CASE("A sweep is whole at the full depth and sampled at the quick one", "[core][sweep]") {
    const bool sampled = sweepsSampled();
    CHECK((sampled || depth() == Depth::full));
    CHECK(sweepStep(11) == (sampled ? 11 : 1));
    CHECK(sweepLimit(1) == (sampled ? 1 : std::numeric_limits<int>::max()));
    CHECK(sweep({1.0, 0.5, 0.25}) == (sampled ? std::vector<double>{1.0} : std::vector<double>{1.0, 0.5, 0.25}));
}

TEST_CASE("HBA_SWEEP gives its test each value this run's depth plays, in turn", "[core][sweep]") {
    const bool sampled = sweepsSampled();
    const std::vector<int> played = sampled ? std::vector<int>{24} : std::vector<int>{24, 29, 35};
    auto values = Catch::Generators::from_range(sweep({24, 29, 35}));
    std::size_t count = 1;
    while (values.next())
        ++count;
    CHECK(count == played.size());
    auto rows = sweep(Catch::Generators::table<int, const char*>({{0, "drums"}, {55, "a sub"}}));
    CHECK(std::get<0>(rows.get()) == 0);
    if (!sampled) {
        REQUIRE(rows.next());
        CHECK(std::get<0>(rows.get()) == 55);
    }
    CHECK_FALSE(rows.next());

    static std::size_t run = 0;
    const int note = HBA_SWEEP(24, 29, 35);
    REQUIRE(run < played.size());
    CHECK(note == played[run++]);
}

TEST_CASE("Splitting a sweep preserves every selected index exactly once", "[core][sweep]") {
    const auto check = [](std::size_t count, std::size_t slices, std::size_t step) {
        for (bool sampled : {false, true}) {
            CAPTURE(count, slices, step, sampled);
            std::vector<std::size_t> expected, played;
            for (std::size_t i = 0; i < count; i += sampled ? step : 1)
                expected.push_back(i);
            for (std::size_t slice = 0; slice < slices; ++slice) {
                const auto indices = detail::sweepSlice(count, slice, slices, step, sampled);
                played.insert(played.end(), indices.begin(), indices.end());
            }
            std::sort(played.begin(), played.end());
            CHECK(played == expected);
        }
    };
    check(100, 8, 25);
    check(100, 4, 25);
    check(100, 10, 4);
    check(36, 4, 4);
    check(101, 4, 5);
    check(3, 8, 25);
    check(0, 1, 1);
    CHECK_THROWS_AS(sweepSlice(100, 0, 0, 1), std::invalid_argument);
    CHECK_THROWS_AS(sweepSlice(100, 0, 1, 0), std::invalid_argument);
    const auto sounds = sweepSlice(100, 3, 8, 25);
    REQUIRE_FALSE(sounds.empty());
    CHECK(sounds.front() == (sweepsSampled() ? 75 : 3));
}
