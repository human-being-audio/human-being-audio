// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "pictures.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>

namespace {
constexpr int kFreeSlot = 26;
}

TEST_CASE("At rest routes play macros and handles store inverse throughRoutes", "[ui]") {
    cr::ui::FakeModel model;
    model.setModRoute(kFreeSlot, cr::makeRoute(cr::ModSource::macro1, cr::ParamId::chirpFocus, 0.5f));
    model.set(cr::ParamId::chirpFocus, 500.0f);
    model.set(cr::ParamId::macro1, 0.5f);
    model.refreshVisuals();
    // chirpFocus reach is 3 octaves -> 0.5 * 0.5 * 3 = +0.75 octaves
    const double expected = 500.0 * std::pow(2.0, 0.75);
    CHECK(model.restParams()[cr::ParamId::chirpFocus] == Catch::Approx(expected).epsilon(1e-4));
    const float stored = model.throughRoutes(cr::ParamId::chirpFocus, 1000.0);
    model.set(cr::ParamId::chirpFocus, stored);
    model.refreshVisuals();
    CHECK(model.restParams()[cr::ParamId::chirpFocus] == Catch::Approx(1000.0).epsilon(1e-4));
}

TEST_CASE("Via scaling modulates route depth smoothly across 0..1", "[ui]") {
    cr::ui::FakeModel model;
    REQUIRE(model.routesVia());
    for (int s = 0; s < cr::kModSlotCount; ++s)
        model.setModRoute(s, cr::ModRoute{});
    model.set(cr::ParamId::dispersion, 0.1f);
    model.setModRoute(kFreeSlot,
                      cr::makeRoute(cr::ModSource::macro2, cr::ParamId::dispersion, 0.6f, {}, cr::ModSource::macro3));
    model.set(cr::ParamId::macro2, 1.0f);
    model.set(cr::ParamId::macro3, 0.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[cr::ParamId::dispersion] == Catch::Approx(0.1f).margin(1e-4f));

    model.set(cr::ParamId::macro3, 0.5f);
    model.refreshVisuals();
    CHECK(model.restParams()[cr::ParamId::dispersion] == Catch::Approx(0.4f).margin(1e-4f));

    model.set(cr::ParamId::macro3, 1.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[cr::ParamId::dispersion] == Catch::Approx(0.7f).margin(1e-4f));
}

TEST_CASE("UI Pictures match cr/crest.h exact analytical laws", "[ui]") {
    cr::ui::FakeModel model;
    model.set(cr::ParamId::dispersion, 0.7f);
    model.set(cr::ParamId::chirpFocus, 900.0f);
    model.set(cr::ParamId::ottDepth, 0.55f);
    model.set(cr::ParamId::clipDrive, 6.0f);
    model.set(cr::ParamId::clipThresh, -2.0f);
    model.set(cr::ParamId::ceiling, -1.0f);
    model.play(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());

    const auto played = model.playedParams();
    cr::ui::Pictures pic{};
    cr::ui::fillPictures(pic, played, model.sampleRate());
    for (int i = 0; i < cr::ui::kCurvePoints; i += 19) {
        const auto idx = static_cast<std::size_t>(i);
        const double hz = static_cast<double>(cr::ui::gridHz(i));
        CHECK(pic.chirpGdMs[idx] ==
              Catch::Approx(cr::law::chirpGroupDelayMs(hz, pic.chirpPlan, model.sampleRate())).margin(1e-4));
        const double x = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(cr::ui::kCurvePoints - 1);
        CHECK(pic.clipTransfer[idx] ==
              Catch::Approx(cr::law::evalClipTransfer(x, pic.clipMode, pic.clipDriveDb, pic.clipThreshDb, pic.clipKnee))
                  .margin(1e-5));
    }

    model.play(false);
    for (int i = 0; i < 30; ++i)
        model.refreshVisuals();
    CHECK_FALSE(model.sounding());
}
