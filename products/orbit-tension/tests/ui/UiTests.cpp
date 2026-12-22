// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "co/ui/editor.h"
#include "fake_model.h"
#include "theme.h"

#include <hba/kit/shell.h>

#include <catch2/catch_test_macros.hpp>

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
