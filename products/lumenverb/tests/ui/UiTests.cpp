// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ap/ui/editor.h"
#include "fake_model.h"
#include "pictures.h"

#include <hba/kit/shell.h>
#include <hba/ui/accessible_controls.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>
#include <set>
#include <string_view>

namespace {
constexpr int kFreeSlot = 26;
}

TEST_CASE("At rest routes play macros and handles store inverse throughRoutes", "[ui]") {
    ap::ui::FakeModel model;
    model.setModRoute(kFreeSlot, ap::makeRoute(ap::ModSource::macro1, ap::ParamId::highCut, 0.5f));
    model.set(ap::ParamId::highCut, 2000.0f);
    model.set(ap::ParamId::macro1, 0.5f);
    model.refreshVisuals();
    // highCut reach is 3 octaves -> 0.5 * 0.5 * 3 = +0.75 octaves
    const double expected = 2000.0 * std::pow(2.0, 0.75);
    CHECK(model.restParams()[ap::ParamId::highCut] == Catch::Approx(expected).epsilon(1e-4));
    const float stored = model.throughRoutes(ap::ParamId::highCut, 4000.0);
    model.set(ap::ParamId::highCut, stored);
    model.refreshVisuals();
    CHECK(model.restParams()[ap::ParamId::highCut] == Catch::Approx(4000.0).epsilon(1e-4));
}

TEST_CASE("Via scaling modulates route depth smoothly across 0..1", "[ui]") {
    ap::ui::FakeModel model;
    REQUIRE(model.routesVia());
    for (int s = 0; s < ap::kModSlotCount; ++s)
        model.setModRoute(s, ap::ModRoute{});
    model.set(ap::ParamId::shimmer, 0.1f);
    model.setModRoute(kFreeSlot,
                      ap::makeRoute(ap::ModSource::macro2, ap::ParamId::shimmer, 0.6f, {}, ap::ModSource::macro3));
    model.set(ap::ParamId::macro2, 1.0f);
    model.set(ap::ParamId::macro3, 0.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[ap::ParamId::shimmer] == Catch::Approx(0.1f).margin(1e-4f));

    model.set(ap::ParamId::macro3, 0.5f);
    model.refreshVisuals();
    CHECK(model.restParams()[ap::ParamId::shimmer] == Catch::Approx(0.4f).margin(1e-4f));

    model.set(ap::ParamId::macro3, 1.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[ap::ParamId::shimmer] == Catch::Approx(0.7f).margin(1e-4f));
}

TEST_CASE("UI Pictures match ap/space.h exact engine formulas", "[ui]") {
    ap::ui::FakeModel model;
    model.set(ap::ParamId::lowCut, 180.0f);
    model.set(ap::ParamId::highCut, 6400.0f);
    model.set(ap::ParamId::tilt, -3.5f);
    model.set(ap::ParamId::shape, 0.8f);
    model.set(ap::ParamId::drive, 0.6f);
    model.play(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());

    const auto played = model.playedParams();
    ap::ui::Pictures pic{};
    ap::ui::fillPictures(pic, played, model.sampleRate());
    for (int i = 0; i < ap::ui::kCurvePoints; i += 19) {
        const auto idx = static_cast<std::size_t>(i);
        const double hz = static_cast<double>(ap::ui::gridHz(i));
        CHECK(pic.toneDb[idx] == Catch::Approx(ap::wetToneDb(hz, played, model.sampleRate())).margin(1e-4));
        const double x = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(ap::ui::kCurvePoints - 1);
        CHECK(pic.driveTransfer[idx] ==
              Catch::Approx(ap::evalBusDrive(x, static_cast<double>(played[ap::ParamId::drive]))).margin(1e-5));
    }

    model.play(false);
    // Reverb tail rings naturally for ~2.4 s; choke door drains tank so pictures return to rest swiftly.
    model.set(ap::ParamId::choke, 1.0f);
    for (int i = 0; i < 60; ++i)
        model.refreshVisuals();
    CHECK_FALSE(model.sounding());
}

TEST_CASE("Every parameter has a control in the editor", "[ui]") {
    ap::ui::FakeModel model;
    ap::ui::Editor editor(model);
    editor.shell().openOffscreen(ap::ui::kDefaultWidth, ap::ui::kDefaultHeight);
    editor.shell().advance(2);
    std::set<std::string_view> controlled;
    const auto collect = [&controlled](const auto& self, const visage::Frame& parent) -> void {
        for (const visage::Frame* child : parent.children()) {
            if (const auto* control = dynamic_cast<const hba::ui::ParameterControl*>(child))
                controlled.insert(control->parameterKey());
            self(self, *child);
        }
    };
    collect(collect, editor.rootFrame());
    for (const auto& spec : ap::kParams) {
        CAPTURE(spec.key);
        CHECK(controlled.contains(spec.key));
    }
}
