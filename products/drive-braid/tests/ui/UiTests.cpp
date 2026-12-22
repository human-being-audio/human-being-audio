// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's model (the kit's reading of Drive Braid): where a handle's ring sits at rest, what a drag stores through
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
    xd::ui::FakeModel model;
    model.set(xd::ParamId::macro2, 0.5f);
    model.refreshVisuals();
    CHECK(model.restParams()[xd::ParamId::lowMid] == Catch::Approx(0.575f));
    const float stored = model.throughRoutes(xd::ParamId::lowMid, 0.85);
    model.set(xd::ParamId::lowMid, stored);
    model.refreshVisuals();
    CHECK(stored == Catch::Approx(0.425f));
    CHECK(model.restParams()[xd::ParamId::lowMid] == Catch::Approx(0.85f));
}

TEST_CASE("A route scaled by another source plays as far as that source is up", "[ui]") {
    xd::ui::FakeModel model;
    REQUIRE(model.routesVia());
    model.set(xd::ParamId::lowSplit, 150.0f);
    model.setModRoute(kFreeSlot,
                      xd::makeRoute(xd::ModSource::macro2, xd::ParamId::lowSplit, 0.25f, {}, xd::ModSource::macro3));
    model.set(xd::ParamId::macro2, 1.0f);
    model.set(xd::ParamId::macro3, 0.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[xd::ParamId::lowSplit] == Catch::Approx(150.0).epsilon(1e-4));
    model.set(xd::ParamId::macro3, 0.5f);
    model.refreshVisuals();
    CHECK(model.restParams()[xd::ParamId::lowSplit] == Catch::Approx(300.0).epsilon(1e-4));
    model.set(xd::ParamId::macro3, 1.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[xd::ParamId::lowSplit] == Catch::Approx(600.0).epsilon(1e-4));
    // The kit's route carries it both ways.
    const hba::kit::Route route = model.route(kFreeSlot);
    CHECK(route.via == static_cast<int>(xd::ModSource::macro3));
    hba::kit::Route cleared = route;
    cleared.via = hba::kit::kNoSource;
    model.setRoute(kFreeSlot, cleared);
    CHECK(model.modRoute(kFreeSlot).via == xd::ModSource::off);
}

TEST_CASE("The moving graph reads the actual engine values and the same rate as the crossover", "[ui]") {
    xd::ui::FakeModel model;
    model.play(true);
    for (int i = 0; i < 10; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());
    CHECK(model.playedParams().values == model.visuals().engine.played);
    CHECK(model.filterRate() ==
          static_cast<double>(model.visuals().engine.sampleRate) * model.visuals().engine.oversampling);
}

TEST_CASE("Playing a saved shape sets its length and feel only on an independent lane", "[ui]") {
    xd::ui::FakeModel model;
    const auto rate = xd::modParam(1, xd::ModField::rate);
    const auto feel = xd::modParam(1, xd::ModField::feel);
    const auto follow = xd::modParam(1, xd::ModField::follow);
    model.set(follow, 0.0f);
    REQUIRE(model.setCurveQuarters(1, 1.5));
    CHECK(xd::kModRateQuarters[static_cast<std::size_t>(model.get(rate))] == 1.0);
    CHECK(model.get(feel) == 1.0f);
    CHECK_FALSE(model.setCurveQuarters(1, 1.49));
    model.set(follow, 1.0f);
    CHECK_FALSE(model.setCurveQuarters(1, 2.0));
    CHECK(xd::kModRateQuarters[static_cast<std::size_t>(model.get(rate))] == 1.0);
    CHECK(model.get(feel) == 1.0f);
    CHECK(model.openGestures() == 0);
}

TEST_CASE("The driven plot resolves knees of every shape and Draw points between pixels", "[ui]") {
    using P = xd::ParamId;
    auto p = xd::Params::defaults();
    xd::ui::TransferPlot plot;
    for (std::size_t i = 0; i < xd::kPoints.size(); ++i)
        p[xd::kPoints[i]] = i % 2 ? -1.f : 1.f;
    for (std::size_t mode = 0; mode < xd::choices::shape.size(); ++mode) {
        p[P::shape] = static_cast<float>(mode);
        for (float drive : {0.f, 3.53f, 8.32f, 11.f, 18.062f, 25.16f, 35.48f, 36.f}) {
            p[P::drive] = drive;
            for (float edge : {0.f, .5f, 1.f}) {
                p[P::edge] = edge;
                p[P::fold] = 1.f;
                p[P::bias] = -1.f;
                xd::Circuit circuit(p);
                plot.set(circuit);
                double error = 0;
                for (int i = 0; i <= 16384; ++i) {
                    const double u = static_cast<double>(i) / 16384;
                    error = std::max(error, std::abs(plot.at(u) - circuit.shape((2 * u - 1) * circuit.drive)));
                }
                CAPTURE(mode, drive, edge);
                CHECK(error < .006);
            }
        }
    }
}

TEST_CASE("The band probe hears a Draw point narrower than a pixel", "[ui]") {
    using P = xd::ParamId;
    auto p = xd::Params::defaults();
    p[P::shape] = static_cast<float>(xd::Shape::draw);
    p[P::drive] = 36;
    p[P::lowFeed] = 18;
    p[P::trim] = 0;
    for (auto id : xd::kPoints)
        p[id] = 0;
    for (const auto id : xd::kPoints) {
        p[id] = 1;
        const auto signal = xd::ui::probeBand(p, 0);
        CHECK(signal.peak == Catch::Approx(1.f).margin(1.e-5));
        p[id] = 0;
    }
}

TEST_CASE("Each mixer pad draws the compensated band solo before its return gain", "[ui]") {
    using P = xd::ParamId;
    auto p = xd::Params::defaults();
    p[P::inputGain] = 5;
    p[P::drive] = 19;
    for (std::size_t i = 0; i < 3; ++i) {
        p[xd::kFeeds[i]] = static_cast<float>(i) * 6.f - 8.f;
        p[xd::kBandWet[i]] = static_cast<float>(i) * .5f;
        p[xd::kReturns[i]] = -12.f;
        for (std::size_t law = 0; law < xd::choices::shape.size(); ++law) {
            p[P::shape] = static_cast<float>(law);
            const xd::Circuit c(p);
            const auto wave = xd::ui::probeBand(p, i);
            for (std::size_t j = 0; j < wave.dry.size(); j += 11) {
                const double x = wave.dry[j];
                const auto stem = c.process(x, x, x, hba::dsp::dbToGain(5.))[i];
                CHECK(wave.wet[j] == Catch::Approx(c.compensate * stem).margin(1.e-5));
            }
        }
    }
}
