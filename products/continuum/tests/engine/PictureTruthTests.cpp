// SPDX-License-Identifier: AGPL-3.0-or-later
// Precision truth tests (precision.md): measure the engine's actual filter & crossover objects
// with hba::dsp::probe against the analytical formulas drawn by the studio kit UI.
#include "cn/dsp_law.h"
#include "cn/modulators.h"

#include <hba/dsp/crossover.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>

using namespace cn;

TEST_CASE("Drawn LR4 Mono Sub Shield curves match hba::dsp::Lr4Split to 0.02 dB across rates", "[engine][truth]") {
    constexpr std::array<double, 2> kRates{48000.0, 96000.0};
    constexpr std::array<double, 3> kSplits{40.0, 95.0, 200.0};
    constexpr std::array<double, 6> kProbeHz{25.0, 55.0, 95.0, 200.0, 1200.0, 12000.0};

    for (double sr : kRates) {
        for (double split : kSplits) {
            const auto coefs = hba::dsp::butterworth(split, sr);
            for (double hz : kProbeHz) {
                hba::dsp::Lr4Lowpass lp;
                hba::dsp::Lr4Highpass hp;
                const double measLp = hba::dsp::probe::gainDbAt([&](double x) { return lp.process(coefs, x); }, hz, sr);
                const double measHp = hba::dsp::probe::gainDbAt([&](double x) { return hp.process(coefs, x); }, hz, sr);
                const double drawnLp = hba::dsp::probe::toDb(law::lr4LowpassMag(hz, split, sr));
                const double drawnHp = hba::dsp::probe::toDb(law::lr4HighpassMag(hz, split, sr));
                if (drawnLp > -55.0)
                    CHECK(measLp == Catch::Approx(drawnLp).margin(0.02));
                if (drawnHp > -55.0)
                    CHECK(measHp == Catch::Approx(drawnHp).margin(0.02));
            }
        }
    }
}

TEST_CASE("Drawn Post-Filter + Bilinear Tilt EQ matches actual SVF + TiltState chain to 0.05 dB", "[engine][truth]") {
    constexpr std::array<double, 2> kRates{48000.0, 96000.0};
    constexpr std::array<FilterMode, 4> kModes{FilterMode::lowpass, FilterMode::bandpass, FilterMode::highpass,
                                               FilterMode::notch};
    constexpr std::array<double, 3> kCutoffs{180.0, 1400.0, 8500.0};
    constexpr std::array<double, 2> kRes{0.0, 0.72};
    constexpr std::array<double, 3> kTilts{-9.0, 0.0, 9.0};
    constexpr std::array<double, 5> kProbeHz{60.0, 320.0, 1000.0, 3600.0, 14000.0};

    for (double sr : kRates) {
        for (FilterMode mode : kModes) {
            for (double fc : kCutoffs) {
                for (double res : kRes) {
                    const auto svfCoefs = hba::dsp::SvfCoefs::make(fc, law::filterQFromRes(res), sr);
                    for (double tilt : kTilts) {
                        const auto tiltCoefs = law::TiltCoefs::make(tilt, sr);
                        for (double hz : kProbeHz) {
                            hba::dsp::SvfState svf;
                            law::TiltState ts;
                            const double meas = hba::dsp::probe::gainDbAt(
                                [&](double x) {
                                    double y = x;
                                    switch (mode) {
                                    case FilterMode::lowpass:
                                        y = svf.lowpass(svfCoefs, x);
                                        break;
                                    case FilterMode::bandpass:
                                        y = svf.bandpass(svfCoefs, x);
                                        break;
                                    case FilterMode::highpass:
                                        y = svf.highpass(svfCoefs, x);
                                        break;
                                    case FilterMode::notch:
                                        y = svf.notch(svfCoefs, x);
                                        break;
                                    }
                                    return ts.process(tiltCoefs, y);
                                },
                                hz, sr);
                            const double drawn = law::postChainMagDb(hz, mode, fc, res, tilt, sr);
                            if (drawn > -50.0)
                                CHECK(meas == Catch::Approx(drawn).margin(0.05));
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("Tilt EQ maintains exact 0.00 dB pivot at 1000 Hz across full +/-12 dB range", "[engine][truth]") {
    for (double tilt : {-12.0, -6.0, 0.0, 6.0, 12.0}) {
        const auto c = law::TiltCoefs::make(tilt, 48000.0);
        law::TiltState st;
        const double atPivot = hba::dsp::probe::gainDbAt([&](double x) { return st.process(c, x); }, 1000.0, 48000.0);
        CHECK(atPivot == Catch::Approx(0.0).margin(0.02));
    }
}
