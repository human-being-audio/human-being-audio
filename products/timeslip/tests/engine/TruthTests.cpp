// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Precision truth tests: every Timeslip display formula measured against the real engine DSP.
#include "tl/engine.h"
#include "tl/wet_tone.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

TEST_CASE("Truth: Studio Filter + Tilt picture matches measured engine response within 0.05 dB", "[truth]") {
    constexpr double sr = 48000.0;
    constexpr int quality = 4;
    const double filterRate = sr * quality;
    const std::array<hba::dsp::FilterModel, 5> models{
        hba::dsp::FilterModel::lp12, hba::dsp::FilterModel::lp24,  hba::dsp::FilterModel::hp24,
        hba::dsp::FilterModel::bp12, hba::dsp::FilterModel::notch,
    };

    for (const auto model : models) {
        tl::Engine engine;
        engine.prepare(sr, quality);
        tl::Params p = tl::Params::defaults();
        p.set(tl::ParamId::timeDepth, 0.0f);
        p.set(tl::ParamId::filterOn, 1.0f);
        p.set(tl::ParamId::filterModel, static_cast<float>(model));
        p.set(tl::ParamId::filterCutoff, 1400.0f);
        p.set(tl::ParamId::filterRes, 0.35f);
        p.set(tl::ParamId::tilt, 4.5f);
        p.set(tl::ParamId::drive, 0.0f);
        p.set(tl::ParamId::limit, 0.0f);

        for (const double hz : {120.0, 500.0, 1400.0, 4200.0, 9500.0}) {
            engine.clearAudio();
            // Small-signal probe (-40 dBFS) so resonant filter peaks stay in the linear small-signal region.
            const double measuredDb = hba::dsp::probe::gainDbAt(
                [&](double x) {
                    float l = static_cast<float>(0.01 * x);
                    float r = static_cast<float>(0.01 * x);
                    engine.process(p, {120.0, 0.0, false}, &l, &r, 1);
                    return static_cast<double>(l) * 100.0;
                },
                hz, sr);
            const double drawnDb =
                hba::dsp::probe::toDb(tl::filterAndTiltGain(model, true, 1400.0, 0.35, 0.5, 4.5, hz, sr, filterRate));
            CAPTURE(hba::dsp::filterInfo(model).name, hz, measuredDb, drawnDb);
            if (drawnDb > -45.0)
                CHECK(measuredDb == Catch::Approx(drawnDb).margin(0.05));
        }
    }
}

TEST_CASE("Truth: 3-band LR4 crossover picture matches measured band magnitudes and sums flat", "[truth]") {
    constexpr double sr = 48000.0;
    const double loHz = 160.0;
    const double hiHz = 2800.0;
    const auto cLo = hba::dsp::butterworth(loHz, sr);
    const auto cHi = hba::dsp::butterworth(hiHz, sr);

    for (const double hz : {50.0, 160.0, 650.0, 2800.0, 8500.0}) {
        double wantLo = 0.0, wantMid = 0.0, wantHi = 0.0;
        tl::threeBandMagnitudes(loHz, hiHz, hz, sr, wantLo, wantMid, wantHi);

        hba::dsp::ThreeBandSplit sLo, sMid, sHi, sSum;
        const double gotLo = hba::dsp::probe::gainDbAt(
            [&](double x) {
                double l = 0, m = 0, h = 0;
                sLo.process(cLo, cHi, x, l, m, h);
                return l;
            },
            hz, sr);
        const double gotMid = hba::dsp::probe::gainDbAt(
            [&](double x) {
                double l = 0, m = 0, h = 0;
                sMid.process(cLo, cHi, x, l, m, h);
                return m;
            },
            hz, sr);
        const double gotHi = hba::dsp::probe::gainDbAt(
            [&](double x) {
                double l = 0, m = 0, h = 0;
                sHi.process(cLo, cHi, x, l, m, h);
                return h;
            },
            hz, sr);
        const double gotSum = hba::dsp::probe::gainDbAt(
            [&](double x) {
                double l = 0, m = 0, h = 0;
                sSum.process(cLo, cHi, x, l, m, h);
                return l + m + h;
            },
            hz, sr);

        CAPTURE(hz, gotLo, gotMid, gotHi, gotSum);
        CHECK(gotSum == Catch::Approx(0.0).margin(0.02));
        if (wantLo > 0.02)
            CHECK(gotLo == Catch::Approx(hba::dsp::probe::toDb(wantLo)).margin(0.05));
        if (wantMid > 0.02)
            CHECK(gotMid == Catch::Approx(hba::dsp::probe::toDb(wantMid)).margin(0.05));
        if (wantHi > 0.02)
            CHECK(gotHi == Catch::Approx(hba::dsp::probe::toDb(wantHi)).margin(0.05));
    }
}

TEST_CASE("Truth: ADAA2 drive static transfer matches drawn evalDriveStatic across input levels", "[truth]") {
    constexpr double sr = 48000.0;
    for (const double drv : {0.25, 0.65, 1.0}) {
        tl::Engine engine;
        engine.prepare(sr, 4);
        tl::Params p = tl::Params::defaults();
        p.set(tl::ParamId::timeDepth, 0.0f);
        p.set(tl::ParamId::drive, static_cast<float>(drv));
        p.set(tl::ParamId::limit, 0.0f);

        for (const double level : {-0.7, -0.25, 0.25, 0.7}) {
            engine.clearAudio();
            std::vector<float> L(512, static_cast<float>(level)), R(512, static_cast<float>(level));
            engine.process(p, {120.0, 0.0, false}, L.data(), R.data(), 512);
            const double got = static_cast<double>(L.back());
            const double want = tl::evalDriveStatic(level, drv);
            CAPTURE(drv, level, got, want);
            CHECK(got == Catch::Approx(want).margin(0.01));
        }
    }
}

TEST_CASE("Truth: meter telemetry reports exact sample peaks played by the engine", "[truth]") {
    constexpr double sr = 48000.0;
    tl::Engine engine;
    engine.prepare(sr, 4);
    tl::Params p = tl::Params::defaults();
    p.set(tl::ParamId::timeDepth, 0.0f);
    p.set(tl::ParamId::inputGain, -6.0f);
    p.set(tl::ParamId::mix, 0.0f);
    p.set(tl::ParamId::limit, 0.0f);

    std::vector<float> L(4800), R(4800);
    for (int i = 0; i < 4800; ++i)
        L[static_cast<std::size_t>(i)] = R[static_cast<std::size_t>(i)] =
            0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 441.0f * static_cast<float>(i) / static_cast<float>(sr));
    engine.process(p, {120.0, 0.0, true}, L.data(), R.data(), 4800);

    float measuredPeak = 0.0f;
    for (float v : L)
        measuredPeak = std::max(measuredPeak, std::abs(v));
    const auto& t = engine.telemetry();
    CHECK(static_cast<double>(t.inPeakL) == Catch::Approx(0.5 * std::pow(10.0, -6.0 / 20.0)).epsilon(0.005));
    CHECK(static_cast<double>(t.outPeakL) == Catch::Approx(static_cast<double>(measuredPeak)).epsilon(1e-5));
    CHECK(t.gainReductionDb == 0.0f);
}

TEST_CASE("Truth: Motion modulator phase matches hba::dsp::laneTimePhase over played timeline", "[truth]") {
    constexpr double sr = 48000.0;
    tl::Engine engine;
    engine.prepare(sr, 4);
    tl::Params p = tl::Params::defaults();
    p.set(tl::ParamId::mod1On, 1.0f);
    p.set(tl::ParamId::mod1Rate, 5.0f); // 1 bar
    p.set(tl::ParamId::mod1Feel, 1.0f); // Dotted
    p.set(tl::ParamId::mod1Speed, 1.5f);
    p.set(tl::ParamId::mod1Swing, 0.62f);
    p.set(tl::ParamId::mod1Phase, 45.0f);

    std::vector<float> L(256, 0.0f), R(256, 0.0f);
    const double bpm = 128.0;
    for (int step = 0; step < 12; ++step) {
        const double ppq = static_cast<double>(step) * 0.37;
        engine.process(p, {bpm, ppq, true}, L.data(), R.data(), 256);
        const auto& t = engine.telemetry();
        const double expected = hba::dsp::laneTimePhaseAt(t.modTime[0], t.modClock[0]);
        CHECK(static_cast<double>(t.modPhase[0]) == Catch::Approx(expected).margin(1e-5));
    }
}
