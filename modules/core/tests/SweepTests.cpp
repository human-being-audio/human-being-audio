// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/test/sweep.h>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <limits>
#include <tuple>
#include <vector>

using namespace hba::core::test;

TEST_CASE("A sampled sweep plays its first value, and a whole one every value", "[core][sweep]") {
    CHECK(detail::sweep({24, 29, 35}, false) == std::vector<int>{24, 29, 35});
    CHECK(detail::sweep({24, 29, 35}, true) == std::vector<int>{24});
    CHECK(detail::sweep({false, true}, true) == std::vector<bool>{false});
    CHECK(detail::sweep({44100.0}, true) == std::vector<double>{44100.0});
}

TEST_CASE("Outside the instrumented build every sweep is whole", "[core][sweep]") {
    STATIC_REQUIRE_FALSE(kSweepsSampled);
    STATIC_REQUIRE(sweepStep(11) == 1);
    STATIC_REQUIRE(sweepLimit(1) == std::numeric_limits<int>::max());
    CHECK(sweep({1.0, 0.5, 0.25}) == std::vector<double>{1.0, 0.5, 0.25});
}

TEST_CASE("HBA_SWEEP gives its test each value in turn", "[core][sweep]") {
    auto values = Catch::Generators::from_range(sweep({24, 29, 35}));
    int count = 1;
    while (values.next())
        ++count;
    CHECK(count == 3);
    auto rows = sweep(Catch::Generators::table<int, const char*>({{0, "drums"}, {55, "a sub"}}));
    CHECK(std::get<0>(rows.get()) == 0);
    REQUIRE(rows.next());
    CHECK(std::get<0>(rows.get()) == 55);
    CHECK_FALSE(rows.next());

    static int run = 0;
    const int note = HBA_SWEEP(24, 29, 35);
    REQUIRE(run < 3);
    CHECK(note == std::vector<int>{24, 29, 35}[static_cast<std::size_t>(run++)]);
}
