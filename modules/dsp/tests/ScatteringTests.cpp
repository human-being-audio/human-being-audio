// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/scattering.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

TEST_CASE("KroneckerScattering8 preserves Euclidean norm across all diffusion settings", "[dsp][scattering]") {
    const std::array<double, 8> input{1.0, -0.75, 0.42, 0.88, -0.31, -0.95, 0.17, 0.63};
    double inNormSq = 0.0;
    for (double x : input)
        inNormSq += x * x;

    for (double diff : {0.0, 0.15, 0.35, 0.5, 0.75, 1.0}) {
        const auto m = hba::dsp::KroneckerScattering8::make(diff);
        auto v = input;
        m.apply(v);
        double outNormSq = 0.0;
        for (double x : v)
            outNormSq += x * x;
        CHECK(outNormSq == Catch::Approx(inNormSq).margin(1.0e-12));

        // Zero diffusion must be exact identity.
        if (diff == 0.0) {
            for (std::size_t i = 0; i < 8; ++i)
                CHECK(v[i] == Catch::Approx(input[i]).margin(1.0e-15));
        }
    }

    // At full diffusion, a single impulse scatters equally across all 8 lines (1/sqrt(8) magnitude).
    std::array<double, 8> impulse{1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    hba::dsp::KroneckerScattering8::make(1.0).apply(impulse);
    const double expectedMag = 1.0 / std::sqrt(8.0);
    for (double x : impulse)
        CHECK(std::abs(x) == Catch::Approx(expectedMag).margin(1.0e-12));
}

TEST_CASE("PassiveEnergyTank settles a linear scattering loop that runs away without it", "[dsp][scattering]") {
    constexpr double kLoopGain = 1.35;
    constexpr double kCeiling = 0.5;
    const auto scatter = hba::dsp::KroneckerScattering8::make(1.0);
    struct Energy {
        double loudest = 0.0;
        double last = 0.0;
    };
    // Nothing else in the loop limits it, so only the tank can hold it.
    const auto play = [&](bool guarded, int passes) {
        hba::dsp::PassiveEnergyTank tank;
        tank.prepare(48000.0);
        std::array<double, 8> state{0.8, -0.2, 0.4, 0.0, -0.5, 0.3, -0.1, 0.6};
        Energy energy;
        for (int i = 0; i < passes; ++i) {
            scatter.apply(state);
            const double g = guarded ? tank.regulate(state, kCeiling) : 1.0;
            energy.last = 0.0;
            for (double& s : state) {
                s *= kLoopGain * g;
                energy.last += s * s / 8.0;
            }
            energy.loudest = std::max(energy.loudest, energy.last);
        }
        return energy;
    };

    CHECK(play(false, 200).last > 1.0e20);
    const auto held = play(true, 48000);
    // It rests where the tank's gain, 1 / (0.5 + energy / ceiling), undoes the loop's.
    CHECK(held.last == Catch::Approx(kCeiling * (kLoopGain - 0.5)).epsilon(1.0e-6));
    CHECK(held.loudest < 30.0);

    hba::dsp::PassiveEnergyTank quiet;
    quiet.prepare(48000.0);
    for (int i = 0; i < 48000; ++i)
        quiet.regulate(std::array<double, 8>{0.4, -0.4, 0.4, -0.4, 0.4, -0.4, 0.4, -0.4}, kCeiling);
    CHECK(quiet.gain() == 1.0);
}

TEST_CASE("Dark Velvet Noise contour morphs from exponential decay to reverse suction swell", "[dsp][scattering]") {
    // Tight decay (-1): start is much louder than late tail.
    const double decayEarly = hba::dsp::nonExponentialContour(0.08, -1.0);
    const double decayLate = hba::dsp::nonExponentialContour(0.85, -1.0);
    CHECK(decayEarly > decayLate * 8.0);

    // Reverse suction swell (+1): late swell is much louder than early onset, and shuts cleanly at u=1.
    const double swellEarly = hba::dsp::nonExponentialContour(0.10, 1.0);
    const double swellLate = hba::dsp::nonExponentialContour(0.92, 1.0);
    const double swellEnd = hba::dsp::nonExponentialContour(1.0, 1.0);
    CHECK(swellLate > swellEarly * 20.0);
    CHECK(swellEnd == Catch::Approx(0.0).margin(1.0e-9));

    // Boxcar DVN pulse magnitude rolls off smoothly with pulse width and equals 1.0 at DC / W=1.
    CHECK(hba::dsp::dvnPulseMagnitude(1000.0, 1.0, 48000.0) == Catch::Approx(1.0).margin(1.0e-12));
    CHECK(hba::dsp::dvnPulseMagnitude(0.0, 8.0, 48000.0) == Catch::Approx(1.0).margin(1.0e-12));
    CHECK(hba::dsp::dvnPulseMagnitude(6000.0, 8.0, 48000.0) == Catch::Approx(0.0).margin(1.0e-9));

    // Every stratum [k/N, (k+1)/N) holds exactly one pulse, and any prefix spans [0, 1) evenly.
    constexpr auto table = hba::dsp::makeDvnTable<128>();
    std::array<int, 128> strata{};
    for (const auto& p : table) {
        REQUIRE(p.normTime >= 0.0);
        REQUIRE(p.normTime < 1.0);
        const auto s = static_cast<std::size_t>(p.normTime * 128.0);
        ++strata[s];
    }
    for (int count : strata)
        CHECK(count == 1);

    for (std::size_t prefix : {16u, 48u, 80u}) {
        int late = 0;
        for (std::size_t i = 0; i < prefix; ++i)
            late += table[i].normTime >= 0.5 ? 1 : 0;
        CHECK(late >= static_cast<int>(prefix * 35 / 100));
        CHECK(late <= static_cast<int>(prefix * 65 / 100));
    }
}
