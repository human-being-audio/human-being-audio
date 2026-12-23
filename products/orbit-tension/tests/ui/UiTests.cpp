// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "co/ui/editor.h"
#include "fake_model.h"
#include "pictures.h"
#include "theme.h"

#include <hba/kit/shell.h>
#include <hba/ui/accessible_controls.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>
#include <string_view>

TEST_CASE("Orbit Tension editor opens offscreen and steps cleanly through every station, Motion, and Library", "[ui]") {
    co::ui::FakeModel model;
    co::ui::Editor editor(model);
    auto& shell = editor.shell();
    shell.openOffscreen(co::ui::kDefaultWidth, co::ui::kDefaultHeight);
    shell.advance(20);

    for (int f = 0; f < co::ui::kStationCount; ++f) {
        editor.setFocus(f);
        shell.advance(10);
    }
    for (int t = 0; t <= co::ui::kResponsesTab; ++t) {
        editor.setFocus(co::ui::kStationCount, t);
        shell.advance(10);
    }
    editor.setFocus(co::ui::kStationCount + 1);
    shell.advance(10);
    CHECK(model.openGestures() == 0);
}

TEST_CASE("The tone picture draws a comb's teeth at the height they play, all the way up", "[ui]") {
    co::ui::FakeModel model;
    co::ui::Context ctx(model);
    co::ui::Pictured pictured(ctx);
    model.set(co::ParamId::filterModel, static_cast<float>(hba::dsp::FilterModel::combPos));
    model.set(co::ParamId::filterCutoff, 110.0f);
    model.set(co::ParamId::filterRes, 0.70f);
    model.set(co::ParamId::tilt, 0.0f);

    const auto& picture = pictured.rest();
    const co::PostToneResponse plays(picture.filterModel, picture.filterCutoff, picture.filterRes, picture.filterShape,
                                     picture.tiltDb, picture.sr);
    for (double low = 200.0; low < 10000.0; low *= 2.0) {
        double crest = -200.0, trough = 200.0;
        for (double hz = low; hz < 2.0 * low; hz += 0.5) {
            crest = std::max(crest, plays.db(hz));
            trough = std::min(trough, plays.db(hz));
        }
        double highest = -200.0, lowest = 200.0;
        for (int i = 0; i < co::ui::kCurvePoints; ++i) {
            const double hz = static_cast<double>(co::ui::gridHz(i));
            if (hz < low || hz >= 2.0 * low)
                continue;
            highest = std::max(highest, static_cast<double>(picture.postToneDb[static_cast<std::size_t>(i)]));
            lowest = std::min(lowest, static_cast<double>(picture.postToneDb[static_cast<std::size_t>(i)]));
        }
        INFO("the octave from " << low << " Hz");
        CHECK(highest == Catch::Approx(crest).margin(0.5));
        CHECK(lowest == Catch::Approx(trough).margin(0.5));
    }
}

TEST_CASE("Every parameter has a control in the editor", "[ui]") {
    co::ui::FakeModel model;
    co::ui::Editor editor(model);
    editor.shell().openOffscreen(co::ui::kDefaultWidth, co::ui::kDefaultHeight);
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
    for (const auto& spec : co::kParams) {
        CAPTURE(spec.key);
        CHECK(controlled.contains(spec.key));
    }
}
