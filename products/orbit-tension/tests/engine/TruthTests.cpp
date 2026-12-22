#include "co/engine.h"
#include "co/field_law.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

TEST_CASE("Drawn Phaser-DDL response matches engine PhaserBank12 DSP within 0.05 dB", "[engine][truth]") {
    constexpr double sr = 48000.0;
    const auto law = co::PhaserDdlLaw::make(0.35, 0.60, 0.85, -0.60, 0.30, 0.25);
    const auto coefs = law.phaserCoefs(0.25, sr);

    for (const double hz : {110.0, 290.0, 740.0, 1850.0, 5200.0, 11800.0}) {
        hba::dsp::PhaserBank12 phaser;
        const double measuredDb =
            hba::dsp::probe::gainDbAt([&phaser, &coefs](double x) { return phaser.process(x, coefs); }, hz, sr);
        const double drawnDb = hba::dsp::PhaserBank12::magnitudeDb(hz, coefs, sr);
        if (drawnDb > -45.0)
            CHECK(measuredDb == Catch::Approx(drawnDb).margin(0.05));
    }
}

TEST_CASE("Drawn Tunable Cavity 3-band response matches engine DSP within 0.05 dB", "[engine][truth]") {
    constexpr double sr = 48000.0;
    const auto law = co::CavityLaw::make(0.50, 0.70, 0.55, 0.0, 0.50, 0.25);
    const auto coefs = law.coefsL(sr);

    for (const double hz : {70.0, 264.0, 736.0, 2200.0, 6332.0, 13000.0}) {
        hba::dsp::TunableCavity3Band cavity;
        const double measuredDb =
            hba::dsp::probe::gainDbAt([&cavity, &coefs](double x) { return cavity.process(x, coefs); }, hz, sr);
        const double drawnDb = hba::dsp::TunableCavity3Band::magnitudeDb(hz, coefs, sr);
        CHECK(measuredDb == Catch::Approx(drawnDb).margin(0.05));
    }
}

TEST_CASE("Drawn Post Tone & Space response (Filter + 1 kHz Tilt) matches Engine output within 0.05 dB",
          "[engine][truth]") {
    constexpr double sr = 48000.0;
    const auto model = hba::dsp::FilterModel::lp12;
    constexpr double cutoffHz = 2400.0;
    constexpr double res01 = 0.45;
    constexpr double shape01 = 0.5;
    constexpr double tiltDb = 4.5;

    auto params = co::Params::defaults();
    params.set(co::ParamId::mix, 1.0f);
    params.set(co::ParamId::subLock, 0.0f);
    params.set(co::ParamId::limit, 0.0f);
    params.set(co::ParamId::glide, 0.0f);
    params.set(co::ParamId::nodeALevel, 0.0f);
    params.set(co::ParamId::nodeBLevel, 0.0f);
    params.set(co::ParamId::nodeCLevel, 0.0f);
    params.set(co::ParamId::nodeDLevel, 0.0f);
    params.set(co::ParamId::fbBtoA, 0.0f);
    params.set(co::ParamId::fbDtoC, 0.0f);
    params.set(co::ParamId::fbSpiral, 0.0f);
    params.set(co::ParamId::drive, 0.0f);
    params.set(co::ParamId::filterModel, static_cast<float>(model));
    params.set(co::ParamId::filterCutoff, static_cast<float>(cutoffHz));
    params.set(co::ParamId::filterRes, static_cast<float>(res01));
    params.set(co::ParamId::filterShape, static_cast<float>(shape01));
    params.set(co::ParamId::tilt, static_cast<float>(tiltDb));

    for (const double hz : {120.0, 480.0, 1000.0, 2400.0, 6200.0, 12000.0}) {
        co::Engine engine;
        engine.prepare(sr, 64);
        engine.setRoutes({});
        const co::Transport tr{128.0, 0.0, true};

        const double measuredDb = hba::dsp::probe::gainDbAt(
            [&](double x) {
                float l = static_cast<float>(x * 0.25);
                float r = l;
                engine.process(params, tr, &l, &r, 1);
                return static_cast<double>(l) * 4.0;
            },
            hz, sr);
        const double drawnDb = co::postToneMagnitudeDb(hz, model, cutoffHz, res01, shape01, tiltDb, sr);
        CHECK(measuredDb == Catch::Approx(drawnDb).margin(0.05));
    }
}
