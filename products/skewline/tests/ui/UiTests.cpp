// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "pictures.h"
#include "sk/wet_tone.h"
#include <numbers>
#include <cmath>
#include "sk/ui/editor.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Skewline UI model reports live Giant-FFT cluster telemetry and exposes destination groups", "[ui]") {
    sk::ui::FakeModel model;
    model.play(true);
    model.set(sk::ParamId::phaseScale, 0.0f);
    model.refreshVisuals();
    CHECK(model.visuals().engine.transformReady);
    CHECK(model.visuals().engine.clusterCount > 0);
    CHECK(!model.destGroupOrder().empty());
}

TEST_CASE("Phase example mirrors around the selected center and zero phase is even", "[ui]") {
    using sk::ui::phaseExample;
    float distance = 0.f;
    for (int i = 0; i < 50; ++i) {
        const auto dx = 0.005f * static_cast<float>(i);
        const auto forward = phaseExample(.25f + dx, 1.f, .25f);
        CHECK(std::abs(forward - phaseExample(.25f - dx, -1.f, .25f)) < 1.e-5f);
        CHECK(std::abs(phaseExample(.25f + dx, 0.f, .25f) - phaseExample(.25f - dx, 0.f, .25f)) < 1.e-5f);
        distance += std::abs(forward - phaseExample(.25f + dx, -1.f, .25f));
    }
    CHECK(distance > 1.f);
}

TEST_CASE("Space uses the half-tilt asymptotes and Ceiling shares the spectrum scale", "[ui]") {
    using namespace sk::ui;
    CHECK(std::abs(toneGainDb(20000, 120, 12, 48000) - 6.f) < .1f);
    CHECK(std::abs(toneGainDb(30, 240, -12, 48000)) < .01f);
    for (float db : {-12.f, -6.f, -1.f, 0.f})
        CHECK(std::abs(kDbAxis.value(kDbAxis.unit(db)) - db) < 1.e-5f);
}

TEST_CASE("The Space trace matches measured wet mid gain across the crossover", "[ui]") {
    for (float hz : {60.f, 120.f, 200.f, 1000.f, 12000.f}) {
        constexpr double sr = 48000.;
        const auto split = hba::dsp::butterworth(120., sr);
        const auto coefs = hba::dsp::TiltCoefs::make(9., sr);
        sk::WetTone tone;
        double e = 0.;
        for (int i = 0; i < 9600; ++i) {
            const auto x = std::cos(2. * std::numbers::pi * hz * i / sr);
            const double y = tone.process(x, x, split, coefs, true)[0];
            if (i >= 4800)
                e += y * y;
        }
        CAPTURE(hz);
        CHECK(std::abs(10. * std::log10(e / 2400.) - sk::ui::toneGainDb(hz, 120.f, 9.f, sr)) < .01);
    }
}
