// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "pictures.h"
#include "tl/ui/editor.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Timeslip UI model reports live cycle, velocity and waveform telemetry", "[ui]") {
    tl::ui::FakeModel model;
    model.play(true);
    model.set(tl::ParamId::timeDepth, 1.0f);
    model.refreshVisuals();
    CHECK(model.sounding());
    CHECK(!model.destGroupOrder().empty());
    CHECK(model.slotData(0).timeCurve.count >= 2);
}

TEST_CASE("Stamping moves on FakeModel updates slot data and revision", "[ui]") {
    tl::ui::FakeModel model;
    const auto revBefore = model.slotsRevision();
    model.stampTimeMove(2, tl::TimeMove::backspin);
    CHECK(model.slotsRevision() > revBefore);
    CHECK(model.slotData(2).name.view() == "Backspin");
}
