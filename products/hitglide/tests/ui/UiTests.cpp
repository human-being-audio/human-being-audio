// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "pictures.h"

#include <hba/dsp/filter_response.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace {
constexpr int kFreeSlot = 26;
}

TEST_CASE("At rest routes play macros and handles store inverse throughRoutes", "[ui]") {
    rc::ui::FakeModel model;
    for (int s = 0; s < rc::kModSlotCount; ++s)
        model.setModRoute(s, rc::ModRoute{});
    model.setModRoute(kFreeSlot, rc::makeRoute(rc::ModSource::macro1, rc::ParamId::filterCutoff, 0.5f));
    model.set(rc::ParamId::filterCutoff, 2000.0f);
    model.set(rc::ParamId::macro1, 0.5f);
    model.refreshVisuals();
    const float stored = model.throughRoutes(rc::ParamId::filterCutoff, 4000.0);
    model.set(rc::ParamId::filterCutoff, stored);
    model.refreshVisuals();
    CHECK(model.restParams()[rc::ParamId::filterCutoff] == Catch::Approx(4000.0).epsilon(1e-3));
}

TEST_CASE("Via scaling modulates route depth smoothly across 0..1", "[ui]") {
    rc::ui::FakeModel model;
    REQUIRE(model.routesVia());
    for (int s = 0; s < rc::kModSlotCount; ++s)
        model.setModRoute(s, rc::ModRoute{});
    model.set(rc::ParamId::satDrive, 0.1f);
    model.setModRoute(kFreeSlot,
                      rc::makeRoute(rc::ModSource::macro2, rc::ParamId::satDrive, 0.6f, {}, rc::ModSource::macro3));
    model.set(rc::ParamId::macro2, 1.0f);
    model.set(rc::ParamId::macro3, 0.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[rc::ParamId::satDrive] == Catch::Approx(0.1f).margin(1e-4f));

    const float reach = static_cast<float>(rc::modDestInfo(*rc::modDestFor(rc::ParamId::satDrive)).reach);
    model.set(rc::ParamId::macro3, 0.5f);
    model.refreshVisuals();
    CHECK(model.restParams()[rc::ParamId::satDrive] == Catch::Approx(0.1f + 0.6f * 0.5f * reach).margin(1e-4f));

    model.set(rc::ParamId::macro3, 1.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[rc::ParamId::satDrive] == Catch::Approx(0.1f + 0.6f * 1.0f * reach).margin(1e-4f));
}

TEST_CASE("UI Pictures match exact hba::dsp::FilterResponse and BallisticPreview formulas", "[ui]") {
    rc::ui::FakeModel model;
    rc::ui::Context ctx(model);
    rc::ui::Pictured pictured(ctx);
    model.set(rc::ParamId::filterModel, static_cast<float>(hba::dsp::FilterModel::lp24));
    model.set(rc::ParamId::filterCutoff, 1800.0f);
    model.set(rc::ParamId::filterRes, 0.40f);
    model.set(rc::ParamId::targetNote, 45.0f); // A2 = 110 Hz
    model.play(true);
    for (int i = 0; i < 30; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());

    const auto& pic = pictured.now();
    const auto played = model.playedParams();
    const auto rate = hba::dsp::FilterRate::make(model.sampleRate());
    hba::dsp::FilterCoefs coefs{};
    coefs.set({rc::filterModelAt(played.choice(rc::ParamId::filterModel)),
               static_cast<double>(played[rc::ParamId::filterCutoff]),
               static_cast<double>(played[rc::ParamId::filterRes]),
               static_cast<double>(played[rc::ParamId::filterShape])},
              rate);
    const hba::dsp::FilterResponse resp(coefs);

    for (int i = 0; i < rc::ui::kCurvePoints; i += 19) {
        const double hz = static_cast<double>(rc::ui::gridHz(i));
        const double expected = std::clamp(resp.db(hz), static_cast<double>(rc::ui::kFloorDb - 6.0f),
                                           static_cast<double>(rc::ui::kCeilingDb + 6.0f));
        CHECK(pic.filterRestDb[static_cast<std::size_t>(i)] == Catch::Approx(expected).margin(1e-2));
    }
    CHECK(pic.traj.totalHits >= 5);
}

TEST_CASE("The filter picture draws a comb's teeth at the height they play, all the way up", "[ui]") {
    rc::ui::FakeModel model;
    rc::ui::Context ctx(model);
    rc::ui::Pictured pictured(ctx);
    model.set(rc::ParamId::filterModel, static_cast<float>(hba::dsp::FilterModel::combPos));
    model.set(rc::ParamId::filterCutoff, 110.0f);
    model.set(rc::ParamId::filterRes, 0.60f);
    model.refreshVisuals();

    const auto params = model.restParams();
    const auto rate = hba::dsp::FilterRate::make(model.sampleRate());
    hba::dsp::FilterCoefs coefs{};
    coefs.set({rc::filterModelAt(params.choice(rc::ParamId::filterModel)),
               static_cast<double>(params[rc::ParamId::filterCutoff]),
               static_cast<double>(params[rc::ParamId::filterRes]),
               static_cast<double>(params[rc::ParamId::filterShape])},
              rate);
    const hba::dsp::FilterResponse resp(coefs);
    const auto& drawn = pictured.rest().filterRestDb;
    for (double low = 200.0; low < 10000.0; low *= 2.0) {
        double crest = -200.0, trough = 200.0;
        for (double hz = low; hz < 2.0 * low; hz += 0.5) {
            crest = std::max(crest, resp.db(hz));
            trough = std::min(trough, resp.db(hz));
        }
        double highest = -200.0, lowest = 200.0;
        for (int i = 0; i < rc::ui::kCurvePoints; ++i) {
            const double hz = static_cast<double>(rc::ui::gridHz(i));
            if (hz < low || hz >= 2.0 * low)
                continue;
            highest = std::max(highest, static_cast<double>(drawn[static_cast<std::size_t>(i)]));
            lowest = std::min(lowest, static_cast<double>(drawn[static_cast<std::size_t>(i)]));
        }
        INFO("the octave from " << low << " Hz");
        CHECK(highest == Catch::Approx(crest).margin(0.5));
        CHECK(lowest == Catch::Approx(trough).margin(0.5));
    }
}
