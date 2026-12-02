// SPDX-License-Identifier: AGPL-3.0-or-later
// The editor's model (the kit's reading of Pole Field): where a handle's ring sits at rest, what a drag stores through
// the routes, how far a route reaches on each control, and that the pictures draw what the engine plays.
#include "fake_model.h"
#include "pictures.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

TEST_CASE("At rest the routes play the macros where they are set, and a handle stores through them", "[ui]") {
    pf::ui::FakeModel model;
    model.setModRoute(20, pf::makeRoute(pf::ModSource::macro2, pf::ParamId::morphX, 0.5f));
    model.set(pf::ParamId::macro2, 0.4f);
    model.set(pf::ParamId::morphX, 0.30f);
    model.refreshVisuals();
    // Default routes: Macro 1 +0.8 on Morph X (at 0), Macro 2 +0.5 here: 0.30 + 0.5 * 0.5 * 0.4.
    CHECK(model.restParams()[pf::ParamId::morphX] == Catch::Approx(0.40f).margin(1e-5f));
    const float stored = model.throughRoutes(pf::ParamId::morphX, 0.65);
    model.set(pf::ParamId::morphX, stored);
    model.refreshVisuals();
    CHECK(model.restParams()[pf::ParamId::morphX] == Catch::Approx(0.65f).margin(1e-4f));
    // Out of reach: the nearest it can.
    CHECK(model.throughRoutes(pf::ParamId::morphX, 0.05) == Catch::Approx(0.0f));
}

TEST_CASE("A route reaches as far on its control as the engine moves it", "[ui]") {
    pf::ui::FakeModel model;
    // Freq: 96 semitones of its 96-semitone set range (what plays may go past it, to +-96, as Key tracks).
    CHECK(model.reach(static_cast<int>(pf::ParamId::freq)) == Catch::Approx(1.0f));
    CHECK(model.moved(static_cast<int>(pf::ParamId::freq), 40.0f, 0.5f).value() == Catch::Approx(88.0f));
    // Sub split: one octave of log2(250 / 40) octaves.
    CHECK(model.reach(static_cast<int>(pf::ParamId::subSplit)) == Catch::Approx(1.0f / std::log2(250.0f / 40.0f)));
    CHECK(model.moved(static_cast<int>(pf::ParamId::subSplit), 100.0f, 1.0f).value() == Catch::Approx(200.0f));
    CHECK(model.reach(static_cast<int>(pf::ParamId::cube)) == 0.0f);
}

TEST_CASE("The stage's response is the engine's: the played values through the same formula", "[ui]") {
    pf::ui::FakeModel model;
    model.play(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());
    const auto played = model.playedParams();
    const auto r = pf::ui::computeResponses(played, model.imprint(), model.sampleRate(), model.oversampling());
    const pf::response::OversamplerResponse os(model.oversampling(), model.sampleRate());
    const pf::response::EffectResponse direct(played, nullptr, model.sampleRate(), model.oversampling(), &os);
    for (int i = 0; i < pf::ui::kCurvePoints; i += 17) {
        const double hz = static_cast<double>(pf::ui::gridHz(i));
        const double db = 20.0 * std::log10(std::abs(direct.at(hz).left));
        CHECK(r.left[static_cast<std::size_t>(i)] == Catch::Approx(db).margin(1e-3));
    }
    model.play(false);
    for (int i = 0; i < 30; ++i) // 300 ms of silence and the pictures rest
        model.refreshVisuals();
    CHECK_FALSE(model.sounding());
}
