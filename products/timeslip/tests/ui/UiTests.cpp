// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "pictures.h"
#include "panels.h"
#include "tl/ui/editor.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Timeslip UI model reports live cycle, velocity and waveform telemetry", "[ui]") {
    tl::ui::FakeModel model;
    model.play(true);
    model.set(tl::ParamId::timeDepth, 1.0f);
    model.refreshVisuals();
    CHECK(model.sounding());
    CHECK(!model.destGroupOrder().empty());
    const auto& hits = model.visuals().engine.tapeHit;
    bool triggered = false;
    for (float pulse : hits) {
        if (pulse == 1.0f)
            triggered = true;
    }
    CHECK(triggered);
    CHECK(model.slotData(0).timeCurve.count >= 2);
}

TEST_CASE("Stamping moves on FakeModel updates slot data and revision", "[ui]") {
    tl::ui::FakeModel model;
    const auto revBefore = model.slotsRevision();
    model.stampTimeMove(2, tl::TimeMove::backspin);
    CHECK(model.slotsRevision() > revBefore);
    CHECK(model.slotData(2).name.view() == "Backspin");
}

namespace {
visage::Frame* findControl(visage::Frame& parent, std::string_view prefix) {
    for (auto* child : parent.children()) {
        if (child->name().starts_with(prefix))
            return child;
        if (auto* found = findControl(*child, prefix))
            return found;
    }
    return nullptr;
}
} // namespace

TEST_CASE("Holding Return keeps a pad engaged until release or focus loss", "[ui][keys]") {
    tl::ui::FakeModel model;
    tl::ui::Context ctx(model);
    model.set(tl::ParamId::playMode, 1);
    model.set(tl::ParamId::launchQuant, 0);
    model.set(tl::ParamId::releaseQuant, 0);
    model.play(true);
    model.refreshVisuals();
    auto stage = tl::ui::makeStage(ctx);
    auto* pads = findControl(*stage, "Performance Slots");
    REQUIRE(pads != nullptr);
    const visage::KeyEvent down(visage::KeyCode::Return, 0, true);
    const visage::KeyEvent up(visage::KeyCode::Return, 0, false);
    for (int finish : {0, 1, 2}) {
        CAPTURE(finish);
        pads->processFocusChanged(true, false);
        CHECK(pads->onKeyPress().callback(down));
        model.refreshVisuals();
        CHECK(model.visuals().engine.slotEngaged);
        if (finish == 0)
            CHECK(pads->onKeyRelease().callback(up));
        else if (finish == 1)
            pads->processFocusChanged(false, false);
        else
            stage.reset();
        model.refreshVisuals();
        CHECK_FALSE(model.visuals().engine.slotEngaged);
        CHECK(model.openGestures() == 0);
    }
}

TEST_CASE("Returning to a clicked tile leaves transport Space with the host", "[ui][keys]") {
    tl::ui::FakeModel model;
    tl::ui::Context ctx(model);
    auto page = tl::ui::makeShapes(ctx);
    auto* tile = findControl(*page, "Clean on slot");
    REQUIRE(tile != nullptr);
    tile->processFocusChanged(true, true);
    tile->processFocusChanged(false, false);
    model.set(tl::ParamId::slot, 1);
    const auto bank = model.slotData(1);
    tile->processFocusChanged(true, false);
    CHECK_FALSE(tile->onKeyPress().callback(visage::KeyEvent(visage::KeyCode::Space, 0, true)));
    CHECK(model.slotData(1) == bank);
}

TEST_CASE("A clicked trace leaves transport to the host when focus returns", "[ui][keys][traces]") {
    tl::ui::FakeModel model;
    tl::ui::Context ctx(model);
    auto page = tl::ui::makeTraces(ctx);
    auto* tile = findControl(*page, "Tape Width");
    REQUIRE(tile != nullptr);
    tile->processFocusChanged(true, true);
    tile->processFocusChanged(false, false);
    tile->processFocusChanged(true, false);
    CHECK_FALSE(tile->onKeyPress().callback(visage::KeyEvent(visage::KeyCode::Space, 0, true)));
    CHECK(ctx.traceLane == 0);
}
