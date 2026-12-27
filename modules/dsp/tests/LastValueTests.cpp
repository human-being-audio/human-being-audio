// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/last_value.h>

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace {

int asked = 0;

struct Halved {
    double operator()(double x) const noexcept {
        ++asked;
        return x * 0.5;
    }
};

std::uint64_t bits(double x) { return std::bit_cast<std::uint64_t>(x); }

} // namespace

TEST_CASE("A kept law is asked once for the same number and again for another", "[dsp][last-value]") {
    asked = 0;
    hba::dsp::LastValue<> kept;
    CHECK(kept(Halved{}, 0.0) == 0.0); // what an unasked key holds is not an answer
    CHECK(asked == 1);
    CHECK(kept(Halved{}, 0.0) == 0.0);
    CHECK(asked == 1);
    CHECK(kept(Halved{}, 6.0) == 3.0);
    CHECK(kept.value() == 3.0);
    CHECK(asked == 2);
    CHECK(kept(Halved{}, 0.0) == 0.0);
    CHECK(asked == 3);
}

TEST_CASE("A kept law tells numbers apart by their bits", "[dsp][last-value]") {
    asked = 0;
    hba::dsp::LastValue<> kept;
    CHECK(bits(kept(Halved{}, 0.0)) == bits(0.0));
    CHECK(bits(kept(Halved{}, -0.0)) == bits(-0.0));
    CHECK(asked == 2);

    constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
    CHECK(std::isnan(kept(Halved{}, kNan)));
    CHECK(std::isnan(kept(Halved{}, kNan)));
    CHECK(asked == 3);
    CHECK(kept(Halved{}, 4.0) == 2.0);
    CHECK(kept(Halved{}, std::nextafter(4.0, 5.0)) == std::nextafter(4.0, 5.0) * 0.5);
    CHECK(asked == 5);
}

TEST_CASE("A kept law is asked again when any one of its numbers changes", "[dsp][last-value]") {
    enum class Shape : std::uint8_t { plain, squared };
    struct Pair {
        double first = 0.0, second = 0.0;
        bool operator==(const Pair&) const = default;
    };
    const auto law = [](Shape shape, int octaves, float gain, double x) noexcept {
        return Pair{shape == Shape::squared ? x * x : x, std::ldexp(static_cast<double>(gain), octaves)};
    };
    hba::dsp::LastValue<4, Pair> kept;
    CHECK(kept(law, Shape::plain, 1, 0.5f, 3.0) == Pair{3.0, 1.0});
    CHECK(kept(law, Shape::squared, 1, 0.5f, 3.0) == Pair{9.0, 1.0});
    CHECK(kept(law, Shape::squared, 2, 0.5f, 3.0) == Pair{9.0, 2.0});
    CHECK(kept(law, Shape::squared, 2, 0.25f, 3.0) == Pair{9.0, 1.0});
    CHECK(kept(law, Shape::squared, 2, 0.25f, 4.0) == Pair{16.0, 1.0});
}

TEST_CASE("A kept law started afresh holds no answer, and a copy holds its own", "[dsp][last-value]") {
    asked = 0;
    hba::dsp::LastValue<> kept;
    CHECK(kept(Halved{}, 8.0) == 4.0);
    auto copy = kept;
    CHECK(copy(Halved{}, 8.0) == 4.0);
    CHECK(asked == 1);
    CHECK(copy(Halved{}, 2.0) == 1.0);
    CHECK(kept(Halved{}, 8.0) == 4.0);
    CHECK(asked == 2);
    kept = {};
    CHECK(kept(Halved{}, 8.0) == 4.0);
    CHECK(asked == 3);
}

TEST_CASE("The kept functions are the functions", "[dsp][last-value]") {
    hba::dsp::LastExp exp;
    hba::dsp::LastExp2 exp2;
    hba::dsp::LastTan tan;
    for (const double x : {0.0, 0.3, 0.3, -1.7, 0.3}) {
        CHECK(bits(exp(x)) == bits(std::exp(x)));
        CHECK(bits(exp2(x)) == bits(std::exp2(x)));
        CHECK(bits(tan(x)) == bits(std::tan(x)));
    }
}
