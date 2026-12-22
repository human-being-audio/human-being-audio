// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "co/ui/editor.h"
#include "fake_model.h"
#include "theme.h"

#include <hba/kit/shell.h>
#include <hba/ui/accessible_controls.h>

#include <catch2/catch_test_macros.hpp>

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
