// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/nonlinear_mod.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <vector>

TEST_CASE("EspBusSaturator preserves small-signal unity slope and bounds peaks", "[dsp][nonlinear_mod]") {
    constexpr double eps = 1.0e-5;
    const double slope =
        (hba::dsp::EspBusSaturator::transfer(eps) - hba::dsp::EspBusSaturator::transfer(-eps)) / (2.0 * eps);
    CHECK(slope == Catch::Approx(1.0).margin(1.0e-4));
    CHECK(hba::dsp::EspBusSaturator::transfer(0.0) == Catch::Approx(0.0).margin(1.0e-12));

    // Asymmetric even-harmonic warmth on moderate signals while strictly staying below ceiling.
    const double pos = hba::dsp::EspBusSaturator::transfer(1.2, 1.6, 0.18);
    const double neg = hba::dsp::EspBusSaturator::transfer(-1.2, 1.6, 0.18);
    CHECK(std::abs(pos) != Catch::Approx(std::abs(neg)).margin(1.0e-3));
    CHECK(std::abs(hba::dsp::EspBusSaturator::transfer(50.0, 1.6, 0.18)) <= 1.6);
    CHECK(std::abs(hba::dsp::EspBusSaturator::transfer(-50.0, 1.6, 0.18)) <= 1.6);

    hba::dsp::EspBusSaturator sat;
    sat.prepare(48000.0);
    double dcSum = 0.0;
    for (int i = 0; i < 48000; ++i) {
        const double x = 1.4 * std::sin(2.0 * hba::dsp::kPi * 220.0 * static_cast<double>(i) / 48000.0);
        const double y = sat.process(x, 1.5, 0.20);
        REQUIRE(std::isfinite(y));
        if (i >= 24000)
            dcSum += y;
    }
    // Integrated DC blocker keeps rectified asymmetric offset near zero.
    CHECK(std::abs(dcSum / 24000.0) < 0.01);
}

TEST_CASE("PhaserBank12 analytical frequency response matches DSP probe across stage counts and bipolar feedback",
          "[dsp][nonlinear_mod]") {
    constexpr double sr = 48000.0;
    for (const int stages : {4, 6, 8, 12}) {
        for (const double fb : {-0.70, 0.0, 0.72}) {
            const auto coefs = hba::dsp::PhaserBank12::Coefs::make(780.0, 0.45, stages, fb, 1.0, sr);
            for (const double hz : {95.0, 260.0, 620.0, 1450.0, 4200.0, 11500.0}) {
                hba::dsp::PhaserBank12 phaser;
                const auto measured = hba::dsp::probe::responseAt(
                    [&phaser, &coefs](double x) { return phaser.process(x, coefs); }, hz, sr);
                const auto analytical = hba::dsp::PhaserBank12::complexResponse(hz, coefs, sr);
                const double measDb = hba::dsp::probe::toDb(std::abs(measured));
                const double predDb = hba::dsp::probe::toDb(std::abs(analytical));
                if (predDb > -50.0) {
                    CHECK(measDb == Catch::Approx(predDb).margin(0.03));
                }
            }
        }
    }
    for (const double rate : {48000.0, 192000.0}) {
        const auto coefs = hba::dsp::PhaserBank12::Coefs::make(40.0, 0.5, 6, -0.5, 1.0, rate);
        for (const double hz : {28.0, 45.0, 95.0, 420.0}) {
            hba::dsp::PhaserBank12 phaser;
            const double measuredDb =
                hba::dsp::probe::gainDbAt([&phaser, &coefs](double x) { return phaser.process(x, coefs); }, hz, rate);
            const double analyticalDb = hba::dsp::PhaserBank12::magnitudeDb(hz, coefs, rate);
            if (analyticalDb > -45.0)
                CHECK(measuredDb == Catch::Approx(analyticalDb).margin(0.05));
        }
    }
}

TEST_CASE("TunableCavity3Band analytical frequency response matches DSP probe", "[dsp][nonlinear_mod]") {
    constexpr double sr = 48000.0;
    const auto coefs = hba::dsp::TunableCavity3Band::Coefs::make(1.0, 0.72, 0.55, 1.0, sr);
    for (const double hz : {60.0, 264.0, 736.0, 1800.0, 6332.0, 14000.0}) {
        hba::dsp::TunableCavity3Band cavity;
        const double measDb =
            hba::dsp::probe::gainDbAt([&cavity, &coefs](double x) { return cavity.process(x, coefs); }, hz, sr);
        const double predDb = hba::dsp::TunableCavity3Band::magnitudeDb(hz, coefs, sr);
        CHECK(measDb == Catch::Approx(predDb).margin(0.03));
    }
    // Reference DP/4 736 Hz cavity peak stands substantially above both 60 Hz HPF rolloff and 14 kHz cone rolloff.
    const double midDb = hba::dsp::TunableCavity3Band::magnitudeDb(736.0, coefs, sr);
    const double subDb = hba::dsp::TunableCavity3Band::magnitudeDb(60.0, coefs, sr);
    const double airDb = hba::dsp::TunableCavity3Band::magnitudeDb(14000.0, coefs, sr);
    CHECK(midDb > subDb + 18.0);
    CHECK(midDb > airDb + 12.0);
}

TEST_CASE("VanDerPolOscFilter forms bounded self-excited limit cycle and stays strictly finite under extreme forcing",
          "[dsp][nonlinear_mod]") {
    constexpr double sr = 48000.0;
    hba::dsp::VanDerPolOscFilter vdp;
    vdp.prepare(sr);

    // Supercritical regime (mu > gamma): tiny seed impulse grows into a stable, bounded limit cycle.
    hba::dsp::VanDerPolOscFilter::Params p{};
    p.freqHz = 220.0;
    p.mu = 1.45;
    p.gamma = 0.25;
    p.beta = 1.5;
    p.inputDrive = 1.0;

    double latePeak = 0.0;
    for (int i = 0; i < 48000; ++i) {
        const double u = (i == 0) ? 0.01 : 0.0;
        const double y = vdp.processRaw(u, p);
        REQUIRE(std::isfinite(y));
        if (i >= 36000)
            latePeak = std::max(latePeak, std::abs(y));
    }
    CHECK(latePeak > 0.35);
    CHECK(latePeak <= 1.0);

    // Extreme high-frequency impulsive forcing must remain bounded and NaN-free.
    vdp.reset();
    p.freqHz = 14000.0;
    p.mu = 3.2;
    p.inputDrive = 6.0;
    for (int i = 0; i < 4096; ++i) {
        const double u = (i % 13 == 0) ? 8.0 : -8.0;
        const double y = vdp.processRaw(u, p);
        REQUIRE(std::isfinite(y));
        CHECK(std::abs(y) <= 1.0);
    }
}

TEST_CASE("DopplerOrbit3D produces physical Doppler pitch shift matching c / (c + v_r)", "[dsp][nonlinear_mod]") {
    constexpr double sr = 48000.0;
    constexpr double f0 = 1000.0;
    hba::dsp::DopplerOrbit3D doppler;
    doppler.prepare(sr);

    // Orbit rapidly at 1.5 Hz between 1.0 m and 11.0 m (radius 5.0 m -> peak radial velocity ~47.1 m/s -> ~14% pitch
    // shift).
    constexpr double orbitHz = 1.5;
    constexpr double minD = 1.0;
    constexpr double maxD = 11.0;

    // Measure zero-crossing instantaneous frequency at receding peak (theta = pi/2) vs approaching peak (theta =
    // 3*pi/2).
    std::vector<double> outL(static_cast<std::size_t>(sr));
    for (std::size_t i = 0; i < outL.size(); ++i) {
        const double t = static_cast<double>(i) / sr;
        const double x = std::sin(hba::dsp::kTwoPi * f0 * t);
        const double theta = hba::dsp::kTwoPi * orbitHz * t;
        const auto frame = doppler.process(x, x, theta, minD, maxD, 0.0, 0.0);
        REQUIRE(std::isfinite(frame.left));
        REQUIRE(std::isfinite(frame.right));
        outL[i] = frame.left;
    }

    const auto measureFreqWindow = [&](double centerSec, double halfWinSec) {
        const auto start = static_cast<std::size_t>(std::max(0.0, (centerSec - halfWinSec) * sr));
        const auto end =
            static_cast<std::size_t>(std::min(static_cast<double>(outL.size() - 1), (centerSec + halfWinSec) * sr));
        int crossings = 0;
        double firstCross = -1.0;
        double lastCross = -1.0;
        for (std::size_t i = start; i + 1 < end; ++i) {
            if (outL[i] <= 0.0 && outL[i + 1] > 0.0) {
                const double frac = -outL[i] / std::max(outL[i + 1] - outL[i], 1.0e-12);
                const double pos = static_cast<double>(i) + frac;
                if (firstCross < 0.0)
                    firstCross = pos;
                lastCross = pos;
                ++crossings;
            }
        }
        return (crossings > 1) ? static_cast<double>(crossings - 1) * sr / (lastCross - firstCross) : 0.0;
    };

    // At t = 0.25 / orbitHz, theta = pi/2: y = yCenter - ry*cos(theta) is increasing -> receding -> pitch drops.
    // At t = 0.75 / orbitHz, theta = 3*pi/2: y is decreasing -> approaching -> pitch rises.
    const double fRecede = measureFreqWindow(0.25 / orbitHz, 0.025);
    const double fApproach = measureFreqWindow(0.75 / orbitHz, 0.025);

    const double ry = 0.5 * (maxD - minD);
    const double peakRadialVel = ry * hba::dsp::kTwoPi * orbitHz;
    const double predRecede = f0 * hba::dsp::DopplerOrbit3D::analyticalPitchRatio(+peakRadialVel);
    const double predApproach = f0 * hba::dsp::DopplerOrbit3D::analyticalPitchRatio(-peakRadialVel);

    CHECK(fRecede < f0 - 80.0);
    CHECK(fApproach > f0 + 80.0);
    CHECK(fRecede == Catch::Approx(predRecede).margin(25.0));
    CHECK(fApproach == Catch::Approx(predApproach).margin(30.0));
}

TEST_CASE("VanDerPolOscFilter tracks high frequencies without stalling at 48 kHz", "[dsp][nonlinear_mod]") {
    constexpr double sr = 48000.0;
    const auto measurePitch = [&](double freqHz) {
        hba::dsp::VanDerPolOscFilter vdp;
        vdp.prepare(sr);
        hba::dsp::VanDerPolOscFilter::Params p{};
        p.freqHz = freqHz;
        p.mu = 0.85;
        p.gamma = 0.25;
        p.beta = 1.5;
        p.inputDrive = 1.0;
        double prev = 0.0;
        int crossings = 0;
        constexpr int kWarmup = 4000;
        constexpr int kWindow = 8000;
        for (int i = 0; i < kWarmup + kWindow; ++i) {
            const double y = vdp.processRaw(i == 0 ? 0.05 : 0.0, p);
            REQUIRE(std::isfinite(y));
            if (i >= kWarmup && prev <= 0.0 && y > 0.0)
                ++crossings;
            prev = y;
        }
        return static_cast<double>(crossings) * sr / static_cast<double>(kWindow);
    };
    const double f6k = measurePitch(6000.0);
    const double f10k = measurePitch(10000.0);
    CHECK(f10k > f6k + 2500.0);
    CHECK(f10k == Catch::Approx(10000.0).epsilon(0.12));
}

TEST_CASE("nonlinear_mod primitives stay finite under non-finite parameters and inputs", "[dsp][nonlinear_mod]") {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();

    CHECK(std::isfinite(hba::dsp::EspBusSaturator::transfer(0.5, nan, nan)));
    CHECK(std::isfinite(hba::dsp::EspBusSaturator::transfer(0.5, inf, -inf)));
    CHECK(hba::dsp::EspBusSaturator::transfer(nan, 1.6, 0.14) == 0.0);

    hba::dsp::DopplerOrbit3D doppler;
    doppler.prepare(48000.0);
    const auto bad = doppler.process(0.5, -0.5, nan, nan, inf, inf, nan);
    CHECK(std::isfinite(bad.left));
    CHECK(std::isfinite(bad.right));
    CHECK(std::isfinite(bad.posX));
    CHECK(std::isfinite(bad.posY));
    CHECK(std::isfinite(bad.distNorm));
    // Subsequent valid audio must remain clean (air filter state was not poisoned).
    const auto ok = doppler.process(0.25, 0.25, 0.5, 1.0, 5.0, 0.8, 0.3);
    CHECK(std::isfinite(ok.left));
    CHECK(std::isfinite(ok.right));
}
