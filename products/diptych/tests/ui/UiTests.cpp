// SPDX-License-Identifier: AGPL-3.0-or-later
// The editor's model (the kit's reading of Diptych): where a handle's ring sits at rest, what a drag stores through
// the routes, how far a route reaches on each control, what a route's `via` does to it, and that the pictures draw
// what the engine plays.
#include "fake_model.h"
#include "pictures.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <memory>

namespace {
constexpr int kFreeSlot = 20; // past the default routes
}

TEST_CASE("At rest the routes play the macros where they are set, and a handle stores through them", "[ui]") {
    dp::ui::FakeModel model;
    model.set(dp::ParamId::f1Cutoff, 1200.0f);
    model.set(dp::ParamId::macro1, 0.5f);
    model.refreshVisuals();
    // Default routes: Macro 1 +37.5% on Filter 1's cutoff, three of its eight octaves: an octave and a half at 50%.
    CHECK(model.restParams()[dp::ParamId::f1Cutoff] == Catch::Approx(1200.0 * std::pow(2.0, 1.5)).epsilon(1e-4));
    const float stored = model.throughRoutes(dp::ParamId::f1Cutoff, 2400.0);
    model.set(dp::ParamId::f1Cutoff, stored);
    model.refreshVisuals();
    CHECK(stored == Catch::Approx(2400.0 / std::pow(2.0, 1.5)).epsilon(1e-4));
    CHECK(model.restParams()[dp::ParamId::f1Cutoff] == Catch::Approx(2400.0).epsilon(1e-4));
}

TEST_CASE("A route reaches as far on its control as the engine moves it", "[ui]") {
    dp::ui::FakeModel model;
    // A cutoff: eight octaves at 100%, so an eighth is one octave.
    CHECK(model.moved(static_cast<int>(dp::ParamId::f1Cutoff), 1000.0f, 0.125f).value() == Catch::Approx(2000.0f));
    CHECK(model.moved(static_cast<int>(dp::ParamId::f2Cutoff), 1000.0f, -0.125f).value() == Catch::Approx(500.0f));
    // Resonance: half its travel.
    CHECK(model.reach(static_cast<int>(dp::ParamId::f1Res)) == Catch::Approx(0.5f));
    CHECK(model.moved(static_cast<int>(dp::ParamId::f1Res), 0.3f, 1.0f).value() == Catch::Approx(0.8f));
    // A choice is not a destination.
    CHECK(model.reach(static_cast<int>(dp::ParamId::f1Model)) == 0.0f);
    CHECK(model.reach(static_cast<int>(dp::ParamId::routing)) == 0.0f);
}

TEST_CASE("A route scaled by another source plays as far as that source is up", "[ui]") {
    dp::ui::FakeModel model;
    REQUIRE(model.routesVia());
    model.set(dp::ParamId::f2Cutoff, 150.0f);
    model.set(dp::ParamId::macro4, 0.0f); // the default route from Macro 4 to this cutoff, out of the way
    // Macro 2 moves Filter 2's cutoff +25% (two octaves), scaled by Macro 3.
    model.setModRoute(kFreeSlot,
                      dp::makeRoute(dp::ModSource::macro2, dp::ParamId::f2Cutoff, 0.25f, {}, dp::ModSource::macro3));
    model.set(dp::ParamId::macro2, 1.0f);
    model.set(dp::ParamId::macro3, 0.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[dp::ParamId::f2Cutoff] == Catch::Approx(150.0).epsilon(1e-4));
    model.set(dp::ParamId::macro3, 0.5f);
    model.refreshVisuals();
    CHECK(model.restParams()[dp::ParamId::f2Cutoff] == Catch::Approx(300.0).epsilon(1e-4));
    model.set(dp::ParamId::macro3, 1.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[dp::ParamId::f2Cutoff] == Catch::Approx(600.0).epsilon(1e-4));
    // The kit's route carries it both ways.
    const hba::kit::Route route = model.route(kFreeSlot);
    CHECK(route.via == static_cast<int>(dp::ModSource::macro3));
    hba::kit::Route cleared = route;
    cleared.via = hba::kit::kNoSource;
    model.setRoute(kFreeSlot, cleared);
    CHECK(model.modRoute(kFreeSlot).via == dp::ModSource::off);
}

TEST_CASE("The pictures are the circuit's formula at what the engine plays", "[ui]") {
    dp::ui::FakeModel model;
    model.set(dp::ParamId::routing, static_cast<float>(dp::Routing::parallel));
    model.play(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());
    const auto played = model.playedParams();
    auto pictures = std::make_unique<dp::ui::Pictures>();
    dp::CircuitResponse through;
    dp::ui::fillPictures(*pictures, played, model.filterRate(), through);
    const dp::CircuitResponse direct(dp::Circuit::of(played), model.filterRate());
    REQUIRE(pictures->drawable[0]);
    for (int i = 0; i < dp::ui::kCurvePoints; i += 17) {
        const double hz = static_cast<double>(dp::ui::gridHz(i));
        const auto at = static_cast<std::size_t>(i);
        CHECK(pictures->total[0][at] == Catch::Approx(20.0 * std::log10(std::abs(direct.total(0, hz)))).margin(1e-3));
        CHECK(pictures->filter[1][0][at] ==
              Catch::Approx(20.0 * std::log10(std::abs(direct.filter(1, 0, hz)))).margin(1e-3));
    }
    // A handle sits on its own filter's curve at its cutoff.
    const double cutoff = static_cast<double>(played[dp::ParamId::f1Cutoff]);
    CHECK(pictures->handleHz[0] == Catch::Approx(cutoff));
    CHECK(pictures->handleDb[0] ==
          Catch::Approx(20.0 * std::log10(std::abs(direct.filter(0, 0, cutoff)))).margin(1e-3));
    model.play(false);
    for (int i = 0; i < 30; ++i) // 300 ms of silence and the pictures rest
        model.refreshVisuals();
    CHECK_FALSE(model.sounding());
}

TEST_CASE("Playing a saved shape sets its length and feel only on an independent lane", "[ui]") {
    dp::ui::FakeModel model;
    const auto rate = dp::modParam(1, dp::ModField::rate);
    const auto feel = dp::modParam(1, dp::ModField::feel);
    const auto follow = dp::modParam(1, dp::ModField::follow);
    model.set(follow, 0.0f);
    REQUIRE(model.setCurveQuarters(1, 1.5));
    CHECK(dp::kModRateQuarters[static_cast<std::size_t>(model.get(rate))] == 1.0);
    CHECK(model.get(feel) == 1.0f);
    CHECK_FALSE(model.setCurveQuarters(1, 1.49));
    model.set(follow, 1.0f);
    CHECK_FALSE(model.setCurveQuarters(1, 2.0));
    CHECK(dp::kModRateQuarters[static_cast<std::size_t>(model.get(rate))] == 1.0);
    CHECK(model.get(feel) == 1.0f);
    CHECK(model.openGestures() == 0);
}
