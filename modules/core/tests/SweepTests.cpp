// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/test/sweep.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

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
