// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/loop_math.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>

namespace {

// The largest error of `ours` against `library` over [lo, hi], relative to the library's value or to `floor`.
template <typename Ours, typename Library>
double worstError(double lo, double hi, double floor, Ours&& ours, Library&& library) {
    std::mt19937_64 rng(590);
    std::uniform_real_distribution<double> spread(lo, hi);
    double worst = 0.0;
    const auto check = [&](double x) {
        const double expected = library(x);
        worst = std::max(worst, std::abs(ours(x) - expected) / std::max(std::abs(expected), floor));
    };
    for (int i = 0; i < 200000; ++i)
        check(spread(rng));
    for (double x : {lo, hi, std::clamp(0.0, lo, hi)})
        check(x);
    return worst;
}

} // namespace

TEST_CASE("The loop maths agrees with the C library far inside a float's rounding", "[dsp]") {
    namespace loop = hba::dsp::loop;
    using std::numbers::pi;
    // Half a float's last place is 6e-8 of its value.
    CHECK(worstError(-1000.0, 1000.0, 0.0, loop::exp2, [](double x) { return std::exp2(x); }) < 1.0e-15);
    CHECK(worstError(-20.0, 20.0, 0.0, loop::exp10, [](double x) { return std::pow(10.0, x); }) < 1.0e-14);
    CHECK(worstError(-240.0, 60.0, 0.0, loop::dbToGain, [](double x) { return std::pow(10.0, x / 20.0); }) < 1.0e-14);
    CHECK(worstError(-0.5 * pi, 0.5 * pi, 1.0, loop::sinQuarter, [](double x) { return std::sin(x); }) < 1.0e-15);
    CHECK(worstError(-0.5 * pi, 0.5 * pi, 1.0, loop::cosQuarter, [](double x) { return std::cos(x); }) < 1.0e-15);
    CHECK(worstError(-30.0, 30.0, 1.0, loop::sin, [](double x) { return std::sin(x); }) < 1.0e-15);
    CHECK(worstError(-1.0e7, 1.0e7, 1.0, loop::sin, [](double x) { return std::sin(x); }) < 1.0e-15);
    CHECK(loop::exp2(0.0) == 1.0);
    CHECK(loop::dbToGain(0.0) == 1.0);
    CHECK(loop::cosQuarter(0.0) == 1.0);
    CHECK(loop::sin(0.0) == 0.0);
}

TEST_CASE("The loop maths' float magnitude is the C library's at every scale a float has", "[dsp]") {
    std::mt19937_64 rng(591);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    std::uniform_int_distribution<int> exponent(-140, 120);
    int apart = 0;
    for (int i = 0; i < 200000; ++i) {
        const float re = std::ldexp(unit(rng), exponent(rng));
        const float im = std::ldexp(unit(rng), exponent(rng));
        const float ours = hba::dsp::loop::magnitude(re, im);
        const float library = std::hypot(re, im);
        apart += std::abs(ours - library) > library * std::numeric_limits<float>::epsilon() ? 1 : 0;
    }
    CHECK(apart == 0);
    CHECK(hba::dsp::loop::magnitude(0.0f, 0.0f) == 0.0f);
}
