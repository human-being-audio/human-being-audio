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
    rm::ui::FakeModel model;
    for (int s = 0; s < rm::kModSlotCount; ++s)
        model.setModRoute(s, rm::ModRoute{});
    model.setModRoute(kFreeSlot, rm::makeRoute(rm::ModSource::macro1, rm::ParamId::dubCutoff, 0.5f));
    model.set(rm::ParamId::dubCutoff, 2000.0f);
    model.set(rm::ParamId::macro1, 0.5f);
    model.refreshVisuals();
    const float stored = model.throughRoutes(rm::ParamId::dubCutoff, 4000.0);
    model.set(rm::ParamId::dubCutoff, stored);
    model.refreshVisuals();
    CHECK(model.restParams()[rm::ParamId::dubCutoff] == Catch::Approx(4000.0).epsilon(1e-3));
}

TEST_CASE("Via scaling modulates route depth smoothly across 0..1", "[ui]") {
    rm::ui::FakeModel model;
    REQUIRE(model.routesVia());
    for (int s = 0; s < rm::kModSlotCount; ++s)
        model.setModRoute(s, rm::ModRoute{});
    model.set(rm::ParamId::drive, 0.1f);
    model.setModRoute(kFreeSlot,
                      rm::makeRoute(rm::ModSource::macro2, rm::ParamId::drive, 0.6f, {}, rm::ModSource::macro3));
    model.set(rm::ParamId::macro2, 1.0f);
    model.set(rm::ParamId::macro3, 0.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[rm::ParamId::drive] == Catch::Approx(0.1f).margin(1e-4f));

    const float reach = static_cast<float>(rm::modDestInfo(*rm::modDestFor(rm::ParamId::drive)).reach);
    model.set(rm::ParamId::macro3, 0.5f);
    model.refreshVisuals();
    CHECK(model.restParams()[rm::ParamId::drive] == Catch::Approx(0.1f + 0.6f * 0.5f * reach).margin(1e-4f));

    model.set(rm::ParamId::macro3, 1.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[rm::ParamId::drive] == Catch::Approx(0.1f + 0.6f * 1.0f * reach).margin(1e-4f));
}

TEST_CASE("UI Pictures match rm/tape.h exact engine formulas", "[ui]") {
    rm::ui::FakeModel model;
    rm::ui::Context ctx(model);
    rm::ui::Pictured pictured(ctx);
    model.set(rm::ParamId::headBump, 0.7f);
    model.set(rm::ParamId::gapLoss, 0.4f);
    model.set(rm::ParamId::tilt, -3.5f);
    model.set(rm::ParamId::drive, 0.65f);
    model.play(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());

    const auto& pic = pictured.now();
    const auto played = model.playedParams();
    for (int i = 0; i < rm::ui::kCurvePoints; i += 19) {
        const auto idx = static_cast<std::size_t>(i);
        const double hz = static_cast<double>(rm::ui::gridHz(i));
        const double expectedMag = rm::tapeToneMagnitude(
            hz, static_cast<rm::TapeSpeed>(played.choice(rm::ParamId::speed)), played[rm::ParamId::headBump],
            played[rm::ParamId::gapLoss], played[rm::ParamId::wear], played[rm::ParamId::tilt], model.sampleRate());
        const double expectedDb = 20.0 * std::log10(std::max(expectedMag, 1.0e-6));
        CHECK(pic.toneDb[idx] == Catch::Approx(expectedDb).margin(1e-3));
    }
}
