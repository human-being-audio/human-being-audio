// SPDX-License-Identifier: GPL-3.0-or-later
// The bench probe measures what it should, and the studio's crossover filters are exactly their
// analogue prototypes read at the bilinear ratio — the rule a picture of them must follow.
#include <hba/dsp/crossover.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace {

using hba::dsp::probe::bilinearRatio;
using hba::dsp::probe::gainDbAt;
using hba::dsp::probe::phaseDegAt;
using hba::dsp::probe::responseAt;
using hba::dsp::probe::toDb;

} // namespace

TEST_CASE("The probe reads a delay's gain and phase", "[probe]") {
    constexpr double fs = 48000.0;
    double z1 = 0.0, z2 = 0.0;
    auto twoSamples = [&](double x) {
        const double y = z2;
        z2 = z1;
        z1 = x;
        return y;
    };
    for (double hz : {50.0, 997.0, 6000.0, 15000.0}) {
        const auto h = responseAt(twoSamples, hz, fs);
        CHECK(std::abs(h) == Catch::Approx(1.0).margin(1.0e-5));
        const double expected = std::remainder(-2.0 * 360.0 * hz / fs, 360.0);
        CHECK(std::remainder(std::arg(h) * 180.0 / 3.14159265358979323846 - expected, 360.0) ==
              Catch::Approx(0.0).margin(1.0e-3));
    }
}

TEST_CASE("An LR4 crossover is its analogue prototype at the bilinear ratio", "[probe]") {
    for (double fs : {48000.0, 192000.0}) {
        for (double fc : {80.0, 400.0, 2500.0}) {
            const auto c = hba::dsp::butterworth(fc, fs);
            for (double hz : {20.0, 0.5 * fc, fc, 2.0 * fc, 5000.0, 18000.0}) {
                hba::dsp::Lr4Lowpass lp;
                hba::dsp::Lr4Highpass hp;
                const double r4 = std::pow(bilinearRatio(hz, fc, fs), 4.0);
                // |LR4| = |Butterworth 2|^2: 1 / (1 + r^4) and r^4 / (1 + r^4).
                CHECK(gainDbAt([&](double x) { return lp.process(c, x); }, hz, fs) ==
                      Catch::Approx(toDb(1.0 / (1.0 + r4))).margin(0.01));
                CHECK(gainDbAt([&](double x) { return hp.process(c, x); }, hz, fs) ==
                      Catch::Approx(toDb(r4 / (1.0 + r4))).margin(0.01));
            }
        }
    }
}

TEST_CASE("An LR4 pair sums flat, half a turn behind at the crossover", "[probe]") {
    constexpr double fs = 48000.0, fc = 250.0;
    const auto c = hba::dsp::butterworth(fc, fs);
    hba::dsp::Lr4Lowpass lp;
    hba::dsp::Lr4Highpass hp;
    auto sum = [&](double x) { return lp.process(c, x) + hp.process(c, x); };
    for (double hz : {30.0, 120.0, 250.0, 900.0, 8000.0})
        CHECK(gainDbAt(sum, hz, fs) == Catch::Approx(0.0).margin(0.01));
    hba::dsp::Lr4Lowpass lp2;
    hba::dsp::Lr4Highpass hp2;
    auto sum2 = [&](double x) { return lp2.process(c, x) + hp2.process(c, x); };
    CHECK(std::abs(phaseDegAt(sum2, fc, fs)) == Catch::Approx(180.0).margin(0.05));
}
