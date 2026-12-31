// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "pictures.h"
#include "panels.h"
#include "tl/ui/editor.h"

#include <catch2/catch_test_macros.hpp>
#include <hba/kit/shell.h>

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

TEST_CASE("Link menus point to the page with the control", "[ui][links]") {
    tl::ui::FakeModel model;
    CHECK(model.destGroup(static_cast<int>(tl::ParamId::bodyShift)) == "Time");
    CHECK(model.destGroup(static_cast<int>(tl::ParamId::scrubOffset)) == "Gate");
    CHECK(model.destGroup(static_cast<int>(tl::ParamId::tapeFlutter)) == "Gate");
}

TEST_CASE("The link inspector follows the selected route through a keyboard edit and slot reuse", "[ui][links]") {
    tl::ui::FakeModel model;
    const auto src = static_cast<int>(tl::ModSource::tapeBright);
    const auto slot = model.ensureRoute(src, static_cast<int>(tl::ParamId::filterCutoff));
    REQUIRE(slot >= 0);
    auto route = model.route(slot);
    route.via = static_cast<int>(tl::ModSource::tapeTone);
    route.map = hba::dsp::straightMap(false);
    model.setRoute(slot, route);
    tl::ui::Context ctx(model);
    CHECK(ctx.links);
    CHECK(ctx.selectedSource == src);
    auto links = tl::ui::makeLinks(ctx);
    auto* depth = findControl(*links, "Link depth");
    REQUIRE(depth != nullptr);
    depth->processFocusChanged(true, false);
    CHECK(depth->onKeyPress().callback(visage::KeyEvent(visage::KeyCode::Right, 0, true)));
    route.amount += 0.01f;
    CHECK(model.route(slot) == route);
    CHECK(model.openGestures() == 0);
    const auto next = model.ensureRoute(src, static_cast<int>(tl::ParamId::drive), 0);
    REQUIRE(next >= 0);
    ctx.selectLink(src, next);
    CHECK(ctx.targets(src).count == 2);
    CHECK(ctx.linkedSlot(src) == next);
    auto other = model.route(next);
    other.source = static_cast<int>(tl::ModSource::tapePitch);
    model.setRoute(next, other);
    CHECK(ctx.linkedSlot(src) == slot);
    model.setRoute(slot, {});
    CHECK(ctx.linkedSlot(src) < 0);
    CHECK_FALSE(depth->onKeyPress().callback(visage::KeyEvent(visage::KeyCode::Left, 0, true)));
    CHECK(model.route(next) == other);
}

TEST_CASE("An automated link follows the host while dragging or choosing a menu action", "[ui][links]") {
    struct Lane final : hba::core::DepthControls {
        hba::core::DepthTarget key = 0;
        float value = 0;
        hba::core::DepthTarget target(int n) const override { return n == 0 ? key : 0; }
        std::string label(int) const override { return {}; }
        void assign(int, hba::core::DepthTarget id, const std::string&, float amount) override {
            key = id;
            value = amount;
        }
        float amount(int) const override { return value; }
        void move(int, float to) override { value = to; }
        void finish() override {}
    } lane;
    tl::ui::FakeModel model;
    const int slot =
        model.ensureRoute(static_cast<int>(tl::ModSource::tapeBright), static_cast<int>(tl::ParamId::drive));
    REQUIRE(slot >= 0);
    const auto patch = model.modRoute(slot);
    model.automation = &lane;
    lane.assign(0, model.depthKey(slot), "Drive", 0.25f);
    tl::ui::Editor editor(model);
    auto& shell = editor.shell();
    shell.openOffscreen(1280, 800);
    shell.advance(10);
    using Pointer = hba::kit::Shell::Pointer;
    shell.pointer(Pointer::down, 952, 78);
    shell.pointer(Pointer::drag, 962, 78);
    CHECK(std::abs(lane.value - 0.35f) < 0.001f);
    lane.value = -0.4f;
    shell.pointer(Pointer::drag, 972, 78);
    CHECK(std::abs(lane.value + 0.3f) < 0.001f);
    shell.pointer(Pointer::up, 972, 78);
    shell.advance(3);
    const auto open = [&] {
        shell.pointer(Pointer::down, 838, 78);
        shell.pointer(Pointer::up, 838, 78);
    };
    open();
    lane.value = 0.7f;
    REQUIRE(shell.choose("Invert depth"));
    CHECK(lane.value == -0.7f);
    CHECK(model.modRoute(slot) == patch);
    open();
    auto replacement = patch;
    replacement.via = tl::ModSource::tapeLevel;
    model.setModRoute(slot, replacement);
    REQUIRE(shell.choose("Remove link"));
    CHECK(model.modRoute(slot) == replacement);
    CHECK(model.openGestures() == 0);
}
