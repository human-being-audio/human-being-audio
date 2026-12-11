// SPDX-License-Identifier: GPL-3.0-or-later
// The bench probe measures what it should, and the studio's crossover filters are exactly their
// analogue prototypes read at the bilinear ratio — the rule a picture of them must follow.
#include <hba/dsp/crossover.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/svf_response.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace {

using hba::dsp::probe::gainDbAt;
using hba::dsp::probe::impulseResponse;
using hba::dsp::probe::impulseResponses;
using hba::dsp::probe::phaseDegAt;
using hba::dsp::probe::responseAt;
using hba::dsp::probe::toDb;
using hba::dsp::response::bilinearRatio;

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

TEST_CASE("One impulse response reads a filter's gain and phase at every frequency", "[probe]") {
    constexpr double fs = 48000.0, fc = 250.0;
    const auto c = hba::dsp::butterworth(fc, fs);
    hba::dsp::Lr4Lowpass lp;
    const auto impulse = impulseResponse([&](double x) { return lp.process(c, x); }, fs, 5.0);
    REQUIRE(impulse.diedAway);
    CHECK(impulse.seconds() < 1.0);
    for (double hz : {30.0, 120.0, 250.0, 900.0, 8000.0}) {
        // Exact where a sine's reading has a floor: -120 dB at 8 kHz.
        const double r4 = std::pow(bilinearRatio(hz, fc, fs), 4.0);
        CHECK(impulse.gainDbAt(hz) == Catch::Approx(toDb(1.0 / (1.0 + r4))).margin(1.0e-4));
        if (hz > 1000.0)
            continue;
        hba::dsp::Lr4Lowpass again;
        const auto sine = responseAt([&](double x) { return again.process(c, x); }, hz, fs);
        CHECK(std::abs(impulse.responseAt(hz) / sine - 1.0) < 1.0e-4);
    }

    double z1 = 0.0, z2 = 0.0;
    const auto delayed = impulseResponse(
        [&](double x) {
            const double y = z2;
            z2 = z1;
            z1 = x;
            return y;
        },
        fs, 1.0);
    REQUIRE(delayed.diedAway);
    for (double hz : {50.0, 997.0, 15000.0})
        CHECK(std::abs(delayed.responseAt(hz) - std::polar(1.0, -2.0 * 6.283185307179586 * hz / fs)) < 1.0e-12);
}

TEST_CASE("An impulse response waits out a comb's echoes, and says when the limit cut it short", "[probe]") {
    // A feedback comb at 20 Hz is silent for all but one sample of every 50 ms.
    constexpr double fs = 48000.0, feedback = 0.5;
    constexpr std::size_t delay = 2400;
    const auto comb = [&](double limitSeconds) {
        std::vector<double> line(delay, 0.0);
        std::size_t at = 0;
        return impulseResponse(
            [&](double x) {
                const double y = x + feedback * line[at];
                line[at] = y;
                at = (at + 1) % delay;
                return y;
            },
            fs, limitSeconds);
    };
    const auto whole = comb(5.0);
    REQUIRE(whole.diedAway);
    // 0.5^46 is the last echo over 1e-14 of the first: the record ends 50 ms after it.
    CHECK(whole.seconds() == Catch::Approx(46.0 * 0.05 + 0.05).margin(0.001));
    CHECK(whole.gainDbAt(20.0) == Catch::Approx(toDb(1.0 / (1.0 - feedback))).margin(1.0e-9));
    CHECK(whole.gainDbAt(30.0) == Catch::Approx(toDb(1.0 / (1.0 + feedback))).margin(1.0e-9));

    const auto cut = comb(1.0);
    CHECK_FALSE(cut.diedAway);
    CHECK(cut.seconds() == Catch::Approx(1.0));
}

TEST_CASE("One run reads every output of a process, and waits for the one that rings longest", "[probe]") {
    // A gain beside a one-pole low-pass at 2 Hz: the first has died away at once, the second after 2.5 s.
    constexpr double fs = 48000.0;
    const double pole = std::exp(-2.0 * 3.14159265358979323846 * 2.0 / fs);
    double state = 0.0;
    const auto sides = impulseResponses(
        [&](double x) {
            state = (1.0 - pole) * x + pole * state;
            return std::array<double, 2>{0.5 * x, state};
        },
        fs, 10.0);
    REQUIRE(sides[0].diedAway);
    REQUIRE(sides[1].diedAway);
    CHECK(sides[0].samples.size() == sides[1].samples.size());
    CHECK(sides[1].seconds() > 2.0);
    CHECK(sides[0].gainDbAt(1000.0) == Catch::Approx(toDb(0.5)).margin(1.0e-9));
    const auto drawn = (1.0 - pole) / (1.0 - pole * std::polar(1.0, -2.0 * 3.14159265358979323846 * 2.0 / fs));
    CHECK(std::abs(sides[1].responseAt(2.0) / drawn - 1.0) < 1.0e-9);
}

TEST_CASE("The probe tells a tone's folded partials from its harmonics", "[probe]") {
    constexpr double fs = 48000.0, f0 = 2637.02, twoPi = 6.283185307179586;
    constexpr std::size_t n = 1u << 15;
    std::vector<double> clean(n), folded(n), edge(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / fs;
        // Harmonics 1, 3 and 5 below Nyquist.
        clean[i] = 0.5 * std::sin(twoPi * f0 * t) + 0.1 * std::sin(twoPi * 3.0 * f0 * t) +
                   0.05 * std::sin(twoPi * 5.0 * f0 * t);
        // ... and the 11th folded about Nyquist, 40 dB under the fundamental.
        folded[i] = clean[i] + 0.005 * std::sin(twoPi * (fs - 11.0 * f0) * t);
        // ... or the 10th, folded to 21.6 kHz, above the band that counts.
        edge[i] = clean[i] + 0.005 * std::sin(twoPi * (fs - 10.0 * f0) * t);
    }
    const double quiet = hba::dsp::probe::inharmonicDb(clean.data(), n, f0, fs);
    const double loud = hba::dsp::probe::inharmonicDb(folded.data(), n, f0, fs);
    const double unheard = hba::dsp::probe::inharmonicDb(edge.data(), n, f0, fs);
    INFO("clean " << quiet << " dB, folded " << loud << " dB, folded above 20 kHz " << unheard << " dB");
    // The window's own leakage is the floor.
    CHECK(quiet < -90.0);
    CHECK(unheard < -90.0);
    // The folded partial's power over the harmonics' (0.5² + 0.1² + 0.05²): -40.3 dB.
    CHECK(loud == Catch::Approx(10.0 * std::log10(0.005 * 0.005 / (0.25 + 0.01 + 0.0025))).margin(0.2));
    // A silent take, or one too short to measure, reads as no measurement, not as a clean one.
    const std::vector<double> silent(n, 0.0);
    CHECK(std::isnan(hba::dsp::probe::inharmonicDb(silent.data(), n, f0, fs)));
    CHECK(std::isnan(hba::dsp::probe::inharmonicDb(clean.data(), 512, f0, fs)));
}
