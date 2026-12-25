// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/test/click.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace {
std::vector<float> sine(double hz, double sampleRate) {
    std::vector<float> take(8192);
    for (std::size_t i = 0; i < take.size(); ++i)
        take[i] =
            static_cast<float>(0.25 * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / sampleRate));
    return take;
}
} // namespace

TEST_CASE("A click is measured above the low sines it breaks, and only where it is", "[core]") {
    using hba::core::test::peakAboveDb;
    for (const double sampleRate : {44100.0, 96000.0}) {
        auto take = sine(110.0, sampleRate);
        CHECK(peakAboveDb(take, sampleRate) < -90.0);
        for (std::size_t i = 4000; i < take.size(); ++i)
            take[i] += 0.1f;
        CHECK(peakAboveDb(take, sampleRate) > -32.0);
        CHECK(peakAboveDb(take, sampleRate, 4200) < -90.0);
        CHECK(peakAboveDb(sine(9000.0, sampleRate), sampleRate, 1000) > -13.0);
        take[5000] = std::numeric_limits<float>::quiet_NaN();
        CHECK(std::isinf(peakAboveDb(take, sampleRate)));
    }
}
