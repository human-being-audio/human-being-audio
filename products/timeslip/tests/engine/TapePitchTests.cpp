// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/tape_pitch.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

TEST_CASE("A centre note and its inverted stereo pair leave the same pitch on tape", "[traces][pitch]") {
    tl::TapePitch detector;
    for (int rate : {8000, 15999, 44100, 48000, 96000, 192000, 384000}) {
        detector.prepare(rate);
        for (double hz : {55.0, 65.0, 220.0, 442.3, 1000.0}) {
            for (double pan : {-1.0, 0.0, 1.0}) {
                CAPTURE(rate, hz, pan);
                detector.clear();
                for (int i = 0; i < rate / 10; ++i) {
                    const double sample = 0.15 * std::sin(2.0 * std::numbers::pi * i * hz / rate);
                    detector.push(sample, pan * sample);
                }
                CHECK(detector.tone() > 0.95);
                REQUIRE(detector.hz() > 0.0);
                CHECK(std::abs(1200.0 * std::log2(detector.hz() / hz)) < 5.0);
            }
        }
    }
}

TEST_CASE("Strong upper partials still leave a fundamental when the first harmonic is absent", "[traces][pitch]") {
    tl::TapePitch detector;
    for (int rate : {8000, 12000, 15999, 44100, 48000, 192000}) {
        detector.prepare(rate);
        for (double hz : {82.4, 297.7, 1000.0}) {
            CAPTURE(rate, hz);
            detector.clear();
            for (int i = 0; i < rate / 10; ++i) {
                const double t = 2.0 * std::numbers::pi * hz * i / rate;
                const double sample = 0.18 * std::sin(2.0 * t) + 0.09 * std::sin(3.0 * t + 0.7);
                detector.push(0.0, sample);
            }
            CHECK(detector.tone() > 0.94);
            REQUIRE(detector.hz() > 0.0);
            CHECK(std::abs(1200.0 * std::log2(detector.hz() / hz)) < 5.0);
        }
    }
}

TEST_CASE("Tape pitch tracks a two-octave glide without octave jumps, even at low level", "[traces][pitch]") {
    tl::TapePitch detector;
    constexpr int rate = 48000;
    detector.prepare(rate);
    for (const double gain : {0.2, 0.001}) {
        detector.clear();
        double phase = 0.0;
        double worst = 0.0;
        for (int i = 0; i < rate; ++i) {
            const double frequency = 110.0 * std::exp2(2.0 * i / rate);
            phase += 2.0 * std::numbers::pi * frequency / rate;
            const double sample = gain * std::sin(phase);
            detector.push(sample, -sample);
            if (i > rate / 20 && i % 48 == 0) {
                const double error =
                    detector.hz() > 0.0 ? std::abs(1200.0 * std::log2(detector.hz() / frequency)) : 1200.0;
                worst = std::max(worst, error);
            }
        }
        CAPTURE(gain);
        CHECK(worst < 60.0);
    }
}

TEST_CASE("Silent tape and noise leave no note, even after a reset mid-period", "[traces][pitch]") {
    tl::TapePitch detector;
    constexpr int rate = 48000;
    detector.prepare(rate);
    for (int i = 0; i < 4507; ++i)
        detector.push(0.0, 0.2 * std::sin(2.0 * std::numbers::pi * 220.0 * i / rate));
    REQUIRE(detector.hz() > 0.0);
    detector.clear();
    CHECK(detector.hz() == 0.0);
    CHECK(detector.tone() == 0.0);
    double peak = 0.0;
    double highest = 0.0;
    unsigned rng = 17;
    for (int i = 0; i < rate; ++i) {
        rng = rng * 1664525U + 1013904223U;
        const double sample = static_cast<double>(rng >> 8) / 16777216.0 - 0.5;
        detector.push(sample, sample);
        peak = std::max(peak, detector.tone());
        highest = std::max(highest, detector.hz());
    }
    CHECK(peak < 0.50);
    CHECK(highest == 0.0);
    for (int i = 0; i < 4507; ++i)
        detector.push(0.0, 0.2 * std::sin(2.0 * std::numbers::pi * 440.0 * i / rate));
    REQUIRE(detector.hz() > 0.0);
    for (int i = 0; i < rate / 40; ++i)
        detector.push(0.0, 0.0);
    CHECK(detector.tone() == 0.0);
    CHECK(detector.hz() == 0.0);
}

TEST_CASE("Decimating the tape must not put a false low note under a high whistle", "[traces][pitch]") {
    tl::TapePitch detector;
    constexpr int rate = 48000;
    detector.prepare(rate);
    for (double hz : {3790.0, 7560.0, 8160.0}) {
        CAPTURE(hz);
        detector.clear();
        for (int i = 0; i < rate / 10; ++i) {
            const double sample = 0.2 * std::sin(2.0 * std::numbers::pi * hz * i / rate);
            detector.push(sample, -sample);
        }
        CHECK(detector.hz() == 0.0);
    }
}
