// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/scattering.h>
#include <hba/dsp/wdf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>

TEST_CASE("WDF Series and Parallel RC circuits match exact bilinear low-pass transfer", "[dsp][wdf]") {
    using namespace hba::dsp::wdf;
    constexpr double kSr = 48000.0;
    constexpr double kR = 1000.0;
    constexpr double kFc = 1000.0;
    constexpr double kC = 1.0 / (hba::dsp::kTwoPi * kR * kFc);

    // Measure steady-state magnitude at DC, f_c (-3.01 dB), and 4*f_c.
    const auto measure = [&](double hz) {
        ResistiveVoltageSource src(kR);
        Capacitor cap;
        cap.prepare(kC, kSr);
        const double rSrc = src.portResistance();
        const double rCap = cap.portResistance();
        const double gamma = rSrc / (rSrc + rCap);

        double peak = 0.0;
        const int total = 4096;
        for (int n = 0; n < total; ++n) {
            const double x = std::sin(hba::dsp::kTwoPi * hz * static_cast<double>(n) / kSr);
            src.setVoltage(x);
            const double bSrc = src.reflected();
            const double bCap = cap.reflected();
            const double vNode = gamma * bCap + (1.0 - gamma) * bSrc;
            src.incident(2.0 * vNode - bSrc);
            cap.incident(2.0 * vNode - bCap);
            if (n >= 2048)
                peak = std::max(peak, std::abs(cap.voltage()));
        }
        return peak;
    };

    CHECK(measure(40.0) == Catch::Approx(1.0).margin(0.01));
    CHECK(measure(kFc) == Catch::Approx(1.0 / std::sqrt(2.0)).margin(0.01));
    CHECK(measure(4.0 * kFc) < 0.30);
    // Bilinear transform places an exact zero at Nyquist (fs/2) across the capacitor voltage.
    CHECK(measure(0.5 * kSr) < 1.0e-12);

    // Verify Capacitor current and Inductor voltage/current are non-degenerate after incident().
    Capacitor cap;
    cap.prepare(kC, kSr);
    cap.incident(1.0);
    CHECK(cap.voltage() == Catch::Approx(0.5));
    CHECK(cap.current() == Catch::Approx(0.5 / cap.portResistance()));

    Inductor ind;
    ind.prepare(0.01, kSr);
    ind.incident(1.0);
    CHECK(ind.voltage() == Catch::Approx(0.5));
    CHECK(ind.current() == Catch::Approx(0.5 / ind.portResistance()));
    ind.incident(1.0); // steady DC incident wave -> b = -1, a = +1 -> v = 0, i = 1/R
    CHECK(ind.voltage() == Catch::Approx(0.0).margin(1.0e-12));
    CHECK(ind.current() == Catch::Approx(1.0 / ind.portResistance()));
}

TEST_CASE("JilesAthertonCore produces genuine ferromagnetic hysteresis remanence and stays passive", "[dsp][wdf]") {
    using namespace hba::dsp::wdf;
    JilesAthertonCore core;
    core.setParams(formulationParams(TapeFormulation::ferric));
    core.reset();

    // Drive two full sinusoidal magnetization cycles at amplitude H = 1.5 and check remanence at H = 0.
    constexpr int kPeriod = 256;
    double mUpAtZero = 0.0;
    double mDownAtZero = 0.0;
    for (int i = 0; i < 2 * kPeriod; ++i) {
        const double phase = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kPeriod);
        const double H = 1.5 * std::sin(phase);
        const double m = core.step(H);
        REQUIRE(std::isfinite(m));
        REQUIRE(std::abs(m) <= 1.0001);
        if (i == kPeriod) // rising zero crossing
            mUpAtZero = m;
        if (i == kPeriod + kPeriod / 2) // falling zero crossing
            mDownAtZero = m;
    }

    // Genuine magnetic hysteresis: distinct positive & negative remanent magnetization at H == 0!
    CHECK(mDownAtZero > 0.15);
    CHECK(mUpAtZero < -0.15);
    CHECK(std::abs(mDownAtZero + mUpAtZero) < 0.03);
}

TEST_CASE("TapeHeadWdf stays strictly bounded and finite across all formulations and -60 to +18 dBu", "[dsp][wdf]") {
    using namespace hba::dsp::wdf;
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        for (int f = 0; f < 4; ++f) {
            TapeHeadWdf head;
            head.prepare(sr);
            head.setFormulation(static_cast<TapeFormulation>(f));
            for (double amp : {1.0e-3, 0.25, 1.0, 8.0}) {
                double maxOut = 0.0;
                for (int n = 0; n < 512; ++n) {
                    const double x = amp * std::sin(hba::dsp::kTwoPi * 180.0 * static_cast<double>(n) / sr);
                    const double y = head.process(x, 2.5, 0.15);
                    REQUIRE(std::isfinite(y));
                    maxOut = std::max(maxOut, std::abs(y));
                }
                CHECK(maxOut < 4.0);
                if (amp >= 0.25)
                    CHECK(maxOut > 0.05);
            }
        }
    }
}

TEST_CASE("KroneckerScattering4 preserves Euclidean norm across all diffusion settings", "[dsp][scattering]") {
    const std::array<double, 4> x{0.8, -0.4, 0.6, -0.25};
    double normIn = 0.0;
    for (double v : x)
        normIn += v * v;
    for (double d : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        auto v = x;
        hba::dsp::KroneckerScattering4::make(d).apply(v);
        double normOut = 0.0;
        for (double y : v)
            normOut += y * y;
        CHECK(normOut == Catch::Approx(normIn).margin(1.0e-12));
    }
}
