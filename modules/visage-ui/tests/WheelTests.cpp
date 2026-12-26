// SPDX-License-Identifier: GPL-3.0-or-later
// What a wheel event is worth (hba/kit/wheel.h).
#include <hba/kit/wheel.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using Catch::Approx;
using hba::kit::WheelSteps;

namespace {

// What Visage reports of a trackpad's points on macOS.
constexpr float lines(float points) { return points * 0.1f; }
constexpr float precise(float points) { return points * 0.008f; }

} // namespace

TEST_CASE("A mouse's notch is one step whatever its size, where only a mouse sends such an event", "[kit][wheel]") {
    WheelSteps wheel;
    for (const float notch : {0.1f, 1.0f, 3.0f, 12.0f}) {
        CHECK(wheel.step(notch, notch, true) == 1);
        CHECK(wheel.step(-notch, -notch, true) == -1);
        CHECK(WheelSteps::notches(notch, notch, true) == 1.0f);
        CHECK(WheelSteps::notches(-notch, 0.0f, true) == -1.0f); // from a window that reports no precise travel
    }
    CHECK(wheel.step(0.0f, 0.0f, true) == 0);
}

TEST_CASE("Fractions of a notch add up to steps where a trackpad sends them", "[kit][wheel]") {
    WheelSteps wheel;
    int steps = 0;
    for (int i = 0; i < 12; ++i)
        steps += wheel.step(0.1f, 0.1f, false);
    CHECK(steps == 1);
    wheel.drop();
    CHECK(wheel.step(1.0f, 1.0f, false) == 1);
    CHECK(wheel.step(3.0f, 3.0f, false) == 1); // two notches in one event are one step, as they were
    CHECK(wheel.step(-1.0f, -1.0f, false) == -1);
}

TEST_CASE("A trackpad moves by its travel on every platform", "[kit][wheel]") {
    for (const bool mouseSendsNotches : {false, true}) {
        WheelSteps wheel;
        int steps = 0;
        for (int i = 0; i < 12; ++i)
            steps += wheel.step(lines(1.0f), precise(1.0f), mouseSendsNotches);
        CHECK(steps == 0);
        for (int i = 0; i < 20; ++i)
            steps += wheel.step(lines(1.0f), precise(1.0f), mouseSendsNotches);
        CHECK(steps == 1); // 31 points
        CHECK(WheelSteps::notches(lines(10.0f), precise(10.0f), mouseSendsNotches) == Approx(0.32f));
    }
}

TEST_CASE("What is left of a step goes when the wheel turns back, and when it is dropped", "[kit][wheel]") {
    WheelSteps wheel;
    CHECK(wheel.add(0.9f) == 0);
    CHECK(wheel.add(-0.2f) == 0);
    CHECK(wheel.add(-0.7f) == 0);
    CHECK(wheel.add(-0.2f) == -1);
    CHECK(wheel.add(-0.8f) == 0);
    wheel.drop();
    CHECK(wheel.add(-0.8f) == 0);
    CHECK(wheel.add(-2.5f) == -3);
}
