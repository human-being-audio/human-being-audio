// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "pictures.h"
#include "wk/ui/editor.h"
#include "wk/wet_tone.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

TEST_CASE("Wakefield UI model reports live 2D wavefield telemetry and exposes destination groups", "[ui]") {
    wk::ui::FakeModel model;
    model.play(true);
    model.set(wk::ParamId::orbitMode, 2.0f);
    model.set(wk::ParamId::orbitRate, 6.0f);
    for (int i = 0; i < 4; ++i)
        model.refreshVisuals();
    CHECK(model.visuals().engine.active);
    CHECK(model.visuals().engine.gridN > 0);
    CHECK(model.visuals().engine.machNumber > 0.05f);
    CHECK(!model.destGroupOrder().empty());
}

TEST_CASE("Pickups tone curve uses half-tilt asymptotes and Ceiling shares spectrum scale", "[ui]") {
    using namespace wk::ui;
    CHECK(std::abs(toneGainDb(20000.0f, 120.0f, 12.0f, 48000.0) - 6.0f) < 0.1f);
    CHECK(std::abs(toneGainDb(30.0f, 240.0f, -12.0f, 48000.0)) < 0.01f);
    for (float db : {-12.0f, -6.0f, -1.0f, 0.0f})
        CHECK(std::abs(kDbAxis.value(kDbAxis.unit(db)) - db) < 1.0e-5f);
}

TEST_CASE("The Pickups tone trace matches measured WetTone mid gain across the crossover", "[ui]") {
    for (float hz : {60.0f, 120.0f, 200.0f, 1000.0f, 12000.0f}) {
        constexpr double sr = 48000.0;
        const auto split = hba::dsp::butterworth(120.0, sr);
        const auto coefs = hba::dsp::TiltCoefs::make(9.0, sr);
        wk::WetTone tone;
        double e = 0.0;
        for (int i = 0; i < 9600; ++i) {
            const auto x = std::cos(2.0 * std::numbers::pi * hz * i / sr);
            const double y = tone.process(x, x, split, coefs, true)[0];
            if (i >= 4800)
                e += y * y;
        }
        CAPTURE(hz);
        CHECK(std::abs(10.0 * std::log10(e / 2400.0) - wk::ui::toneGainDb(hz, 120.0f, 9.0f, sr)) < 0.01);
    }
}
