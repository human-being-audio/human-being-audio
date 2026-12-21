// SPDX-License-Identifier: GPL-3.0-or-later
// A touch screen's fingers, played by the rules the iPad runs (hba/ui/touch_router.h, through Shell::finger): each
// presses a control of its own, so two controls move at once, each inside its own gesture; a finger that lands on a
// control already pressed does nothing; a finger lands on a control within reach; held still it opens the control's
// menu; two quick taps from any fingers are a double-click; a control that takes many fingers takes each.
#include <hba/kit/controls.h>
#include <hba/kit/graph.h>
#include <hba/kit/mod.h>
#include <hba/kit/shell.h>

#include <hba/ui/touch_router.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using hba::kit::Context;
using Pointer = hba::kit::Shell::Pointer;

// Two parameters, and how many gestures each has open.
class PairModel final : public hba::kit::Model {
  public:
    int paramCount() const override { return 2; }
    const hba::kit::ParamInfo& param(int id) const override { return infos_[static_cast<std::size_t>(id)]; }
    float get(int id) const override { return values[static_cast<std::size_t>(id)]; }
    void begin(int id) override {
        ++open[static_cast<std::size_t>(id)];
        ++begun[static_cast<std::size_t>(id)];
    }
    void set(int id, float value) override { values[static_cast<std::size_t>(id)] = value; }
    void end(int id) override { --open[static_cast<std::size_t>(id)]; }
    std::string format(int, float) const override { return {}; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    std::array<float, 2> values{0.5f, 0.5f};
    std::array<int, 2> open{}, begun{};

  private:
    std::array<hba::kit::ParamInfo, 2> infos_{
        {{.key = "position", .name = "Position", .def = 0.5f}, {.key = "cutoff", .name = "Cutoff", .def = 0.5f}}};
};

struct Pair {
    PairModel model;
    Context context{model};
    hba::kit::Shell shell{context, 800.0f, 200.0f};
    hba::kit::Tape position{context, 0, "Position"};
    hba::kit::Tape cutoff{context, 1, "Cutoff"};

    Pair() {
        shell.place(&position, {40.0f, 40.0f, 300.0f, 60.0f});
        shell.place(&cutoff, {440.0f, 40.0f, 300.0f, 60.0f});
        shell.finish();
        shell.openOffscreen(800, 200);
    }
    ~Pair() { shell.release(); }

    // Past whatever a control does after a release (a tape coasts before it closes its gesture).
    void settle() { shell.advance(120); }
};

// Frames at 60 a second for this long.
int frames(double seconds) { return static_cast<int>(seconds * 60.0) + 1; }

// A picture that takes a finger on each of its handles, as a two-handle graph does: what each finger did, in order.
class Handles final : public visage::Frame, public hba::ui::TakesFingers {
  public:
    Handles() { setAcceptsKeystrokes(true); }
    bool fingerDown(int finger, const visage::MouseEvent& e) override {
        log.push_back("down " + std::to_string(finger) + (e.isTouch() ? " touch" : ""));
        return finger <= 2; // two handles
    }
    void fingerDrag(int finger, const visage::MouseEvent&) override { log.push_back("drag " + std::to_string(finger)); }
    void fingerUp(int finger, const visage::MouseEvent& e) override {
        log.push_back((e.isCancelled() ? "cancel " : "up ") + std::to_string(finger));
    }
    void mouseDown(const visage::MouseEvent& e) override { log.push_back(e.isRightButton() ? "menu" : "pointer down"); }

    std::vector<std::string> log;
};

} // namespace

TEST_CASE("Two fingers move two controls at once, each in its own gesture", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;

    shell.pointer(Pointer::move, 190.0f, 70.0f);
    shell.pointer(Pointer::down, 190.0f, 70.0f);
    shell.finger(2, Pointer::down, 590.0f, 70.0f);
    CHECK(model.open == std::array{1, 1});

    // The drags alternate, as two fingers moving together arrive.
    for (int step = 1; step <= 6; ++step) {
        shell.pointer(Pointer::drag, 190.0f - 10.0f * static_cast<float>(step), 70.0f);
        shell.finger(2, Pointer::drag, 590.0f + 10.0f * static_cast<float>(step), 70.0f);
    }
    const float positionMoved = model.values[0], cutoffMoved = model.values[1];
    CHECK(positionMoved != 0.5f);
    CHECK(cutoffMoved != 0.5f);
    CHECK((positionMoved - 0.5f) * (cutoffMoved - 0.5f) < 0.0f); // dragged opposite ways, each followed its own finger

    // The first finger lifts: the second goes on moving its control, and only its control.
    shell.pointer(Pointer::up, 130.0f, 70.0f);
    shell.finger(2, Pointer::drag, 690.0f, 70.0f);
    CHECK(model.values[1] != cutoffMoved);
    const float positionLeft = model.values[0];
    shell.finger(2, Pointer::drag, 700.0f, 70.0f);
    CHECK(model.values[0] == positionLeft);

    shell.finger(2, Pointer::up, 700.0f, 70.0f);
    pair.settle();
    CHECK(model.open == std::array{0, 0});
    CHECK(model.begun == std::array{1, 1});
}

TEST_CASE("A finger that lands on a control already pressed does nothing until it lifts", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;

    shell.pointer(Pointer::move, 190.0f, 70.0f);
    shell.pointer(Pointer::down, 190.0f, 70.0f);
    shell.pointer(Pointer::drag, 170.0f, 70.0f);
    const float held = model.values[0];

    shell.finger(2, Pointer::down, 250.0f, 70.0f); // the same tape
    shell.finger(2, Pointer::drag, 320.0f, 70.0f);
    shell.finger(2, Pointer::up, 320.0f, 70.0f);
    CHECK(model.values[0] == held);
    CHECK(model.open == std::array{1, 0});
    CHECK(model.begun == std::array{1, 0});

    // And the pointer does nothing where a finger holds the control.
    shell.pointer(Pointer::up, 170.0f, 70.0f);
    pair.settle();
    shell.finger(2, Pointer::down, 590.0f, 70.0f);
    shell.pointer(Pointer::move, 640.0f, 70.0f);
    shell.pointer(Pointer::down, 640.0f, 70.0f);
    shell.pointer(Pointer::drag, 700.0f, 70.0f);
    shell.pointer(Pointer::up, 700.0f, 70.0f);
    CHECK(model.begun[1] == 1);
    shell.finger(2, Pointer::up, 590.0f, 70.0f);
    pair.settle();
    CHECK(model.open == std::array{0, 0});
}

TEST_CASE("A finger the system takes ends its control's gesture and leaves the other's open", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;

    shell.pointer(Pointer::move, 190.0f, 70.0f);
    shell.pointer(Pointer::down, 190.0f, 70.0f);
    shell.finger(2, Pointer::down, 590.0f, 70.0f);
    shell.finger(2, Pointer::drag, 620.0f, 70.0f);
    shell.finger(2, Pointer::cancel, 620.0f, 70.0f);
    pair.settle();
    CHECK(model.open == std::array{1, 0});

    shell.pointer(Pointer::up, 190.0f, 70.0f);
    pair.settle();
    CHECK(model.open == std::array{0, 0});
}

TEST_CASE("One modulation source is carried at a time", "[kit][touch]") {
    PairModel model;
    Context context(model);

    REQUIRE(hba::kit::carryStart(context, 1, {10.0f, 10.0f}));
    CHECK_FALSE(hba::kit::carryStart(context, 2, {90.0f, 10.0f})); // a second finger on another source
    CHECK(context.dragSource == 1);
    CHECK(context.dragFrom.x == 10.0f);

    hba::kit::carryCancel(context);
    CHECK(hba::kit::carryStart(context, 2, {90.0f, 10.0f}));
    hba::kit::carryCancel(context);
}

TEST_CASE("A finger held still opens the control's menu and leaves the control as it was", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;
    model.values[1] = 0.8f;

    shell.finger(1, Pointer::down, 590.0f, 70.0f);
    shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds * 0.5));
    CHECK_FALSE(shell.offers("Reset to default").has_value()); // not yet
    shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds * 0.5));
    CHECK(shell.offers("Reset to default") == true);
    CHECK(model.values[1] == 0.8f);

    // Lifting after the menu opens does nothing more to the control.
    shell.finger(1, Pointer::drag, 640.0f, 70.0f);
    shell.finger(1, Pointer::up, 640.0f, 70.0f);
    pair.settle();
    CHECK(model.values[1] == 0.8f);
    CHECK(model.open == std::array{0, 0});

    REQUIRE(shell.choose("Reset to default"));
    CHECK(model.values[1] == 0.5f);
}

TEST_CASE("A finger that moves is a drag and never opens the menu", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;

    shell.finger(1, Pointer::down, 590.0f, 70.0f);
    shell.finger(1, Pointer::drag, 590.0f + hba::ui::TouchRouter::kSlop + 20.0f, 70.0f);
    shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds * 2.0));
    CHECK_FALSE(shell.offers("Reset to default").has_value());
    CHECK(model.values[1] != 0.5f);
    shell.finger(1, Pointer::up, 620.0f, 70.0f);
    pair.settle();
    CHECK(model.open == std::array{0, 0});
}

TEST_CASE("Two quick taps from any fingers are a double-click, and slow ones are not", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;
    model.values[1] = 0.8f;

    shell.finger(1, Pointer::down, 590.0f, 70.0f);
    shell.finger(1, Pointer::up, 590.0f, 70.0f);
    shell.advance(frames(hba::ui::TouchRouter::kRepeatSeconds * 2.0));
    shell.finger(2, Pointer::down, 596.0f, 72.0f);
    shell.finger(2, Pointer::up, 596.0f, 72.0f);
    CHECK(model.values[1] == 0.8f);

    shell.advance(frames(hba::ui::TouchRouter::kRepeatSeconds * 0.5));
    shell.finger(3, Pointer::down, 592.0f, 68.0f);
    shell.finger(3, Pointer::up, 592.0f, 68.0f);
    CHECK(model.values[1] == 0.5f);
    pair.settle();
    CHECK(model.open == std::array{0, 0});
}

TEST_CASE("A finger lands on a control within reach, and on nothing further away", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;

    // The cutoff tape ends at y = 100.
    shell.finger(1, Pointer::down, 590.0f, 100.0f + hba::ui::TouchRouter::kReach + 8.0f);
    shell.finger(1, Pointer::drag, 690.0f, 100.0f + hba::ui::TouchRouter::kReach + 8.0f);
    shell.finger(1, Pointer::up, 690.0f, 100.0f + hba::ui::TouchRouter::kReach + 8.0f);
    pair.settle();
    CHECK(model.begun == std::array{0, 0});

    shell.finger(1, Pointer::down, 590.0f, 100.0f + hba::ui::TouchRouter::kReach - 4.0f);
    CHECK(model.begun == std::array{0, 1});
    shell.finger(1, Pointer::drag, 690.0f, 100.0f + hba::ui::TouchRouter::kReach - 4.0f);
    CHECK(model.values[1] != 0.5f);
    shell.finger(1, Pointer::up, 690.0f, 100.0f + hba::ui::TouchRouter::kReach - 4.0f);
    pair.settle();
    CHECK(model.open == std::array{0, 0});

    // Between two controls within reach of both, the nearer one.
    shell.finger(1, Pointer::down, 340.0f + 30.0f, 70.0f); // 30 from Position's edge, 70 from Cutoff's: neither
    shell.finger(1, Pointer::up, 340.0f + 30.0f, 70.0f);
    shell.finger(1, Pointer::down, 440.0f - 10.0f, 70.0f); // 10 from Cutoff's
    CHECK(model.begun == std::array{0, 2});
    shell.finger(1, Pointer::up, 440.0f - 10.0f, 70.0f);
    pair.settle();
}

TEST_CASE("A control that takes many fingers takes each, numbered, beside the pointer", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;
    Handles handles;
    shell.rootFrame().addChild(&handles);
    handles.setBounds(0.0f, 120.0f, 800.0f, 80.0f);

    shell.finger(7, Pointer::down, 100.0f, 150.0f);
    shell.finger(9, Pointer::down, 400.0f, 150.0f);
    shell.finger(4, Pointer::down, 600.0f, 150.0f); // a third finger: no handle left for it
    shell.finger(7, Pointer::drag, 120.0f, 150.0f);
    shell.finger(4, Pointer::drag, 620.0f, 150.0f);
    shell.finger(9, Pointer::cancel, 400.0f, 150.0f);
    shell.pointer(Pointer::move, 300.0f, 150.0f);
    shell.pointer(Pointer::down, 300.0f, 150.0f); // the mouse beside the fingers
    shell.pointer(Pointer::up, 300.0f, 150.0f);
    shell.finger(7, Pointer::up, 120.0f, 150.0f);
    shell.finger(4, Pointer::up, 620.0f, 150.0f);
    CHECK(handles.log == std::vector<std::string>{"down 1 touch", "down 2 touch", "down 3 touch", "drag 1", "cancel 2",
                                                  "pointer down", "up 1"});
    shell.rootFrame().removeChild(&handles);
}

TEST_CASE("A control that leaves the window takes its fingers' presses with it", "[kit][touch]") {
    Pair pair;
    auto& [model, context, shell, position, cutoff] = pair;
    Handles handles;
    shell.rootFrame().addChild(&handles);
    handles.setBounds(0.0f, 120.0f, 800.0f, 80.0f);

    shell.finger(1, Pointer::down, 100.0f, 150.0f);
    shell.rootFrame().removeChild(&handles);
    shell.finger(1, Pointer::drag, 140.0f, 150.0f);
    shell.finger(1, Pointer::up, 140.0f, 150.0f);
    CHECK(handles.log == std::vector<std::string>{"down 1 touch"});
    CHECK_FALSE(shell.fingerHeld(1));
}

TEST_CASE("Two fingers on two handles of one graph move both, each in its own gesture", "[kit][touch]") {
    PairModel model;
    model.values = {0.2f, 0.8f};
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    hba::kit::Graph graph(context);
    for (int x = 0; x < 2; ++x) {
        hba::kit::Graph::Handle handle;
        handle.name = x == 0 ? "Position" : "Cutoff";
        handle.x = x;
        graph.addHandle(std::move(handle));
    }
    shell.place(&graph, {0.0f, 0.0f, 800.0f, 200.0f});
    shell.finish();
    shell.openOffscreen(800, 200);
    const auto at = [&](std::size_t handle) {
        const visage::Point u = graph.unitOf(handle);
        return visage::Point(graph.toX(u.x), graph.toY(u.y));
    };
    const visage::Point a = at(0), b = at(1);

    shell.finger(1, Pointer::down, a.x, a.y);
    shell.finger(2, Pointer::down, b.x, b.y);
    shell.finger(1, Pointer::drag, a.x + 80.0f, a.y);
    shell.finger(2, Pointer::drag, b.x - 80.0f, b.y);
    CHECK(model.values[0] > 0.25f);
    CHECK(model.values[1] < 0.75f);
    CHECK(model.open == std::array{1, 1});
    CHECK(graph.held());
    shell.finger(1, Pointer::up, a.x + 80.0f, a.y);
    shell.finger(2, Pointer::drag, b.x - 160.0f, b.y);
    CHECK(model.values[1] < 0.65f);
    shell.finger(2, Pointer::up, b.x - 160.0f, b.y);
    CHECK(model.open == std::array{0, 0});
    CHECK(model.begun == std::array{1, 1});
    CHECK_FALSE(graph.held());

    // A second finger landing on a handle already held takes the other one, never the same twice.
    const visage::Point c = at(0);
    shell.finger(1, Pointer::down, c.x, c.y);
    shell.finger(2, Pointer::down, c.x, c.y);
    shell.finger(1, Pointer::drag, c.x + 40.0f, c.y);
    shell.finger(2, Pointer::drag, c.x + 40.0f, c.y);
    CHECK(model.begun == std::array{2, 2});
    shell.finger(1, Pointer::up, c.x + 40.0f, c.y);
    shell.finger(2, Pointer::up, c.x + 40.0f, c.y);
    CHECK(model.open == std::array{0, 0});
    shell.release();
}

TEST_CASE("A button with a second action does neither when a held finger opens the second", "[kit][touch]") {
    PairModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    int clicks = 0, seconds = 0;
    hba::kit::TextButton button(context, "Mutate", [&] { ++clicks; });
    button.setOnRightClick([&] { ++seconds; });
    shell.place(&button, {40.0f, 40.0f, 120.0f, 44.0f});
    shell.finish();
    shell.openOffscreen(800, 200);

    shell.finger(1, Pointer::down, 100.0f, 60.0f);
    shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds * 1.5));
    shell.finger(1, Pointer::up, 100.0f, 60.0f);
    CHECK(seconds == 1);
    CHECK(clicks == 0);

    shell.finger(2, Pointer::down, 100.0f, 60.0f);
    shell.finger(2, Pointer::up, 100.0f, 60.0f);
    CHECK(clicks == 1);

    // A pointer acts when it lets go over the button, and not when it slides off first.
    shell.advance(frames(1.0));
    shell.pointer(Pointer::move, 100.0f, 60.0f);
    shell.pointer(Pointer::down, 100.0f, 60.0f);
    CHECK(clicks == 1);
    shell.pointer(Pointer::up, 100.0f, 60.0f);
    CHECK(clicks == 2);
    shell.pointer(Pointer::down, 100.0f, 60.0f);
    shell.pointer(Pointer::drag, 400.0f, 60.0f);
    shell.pointer(Pointer::up, 400.0f, 60.0f);
    CHECK(clicks == 2);
    shell.release();
}

namespace {

// A panel as tall in a narrow column as it says, with the cutoff tape across it where it has one.
class ColumnPanel final : public hba::kit::Panel {
  public:
    ColumnPanel(Context& context, float narrowHeight, bool withTape)
        : Panel(context), height_(narrowHeight),
          tape_(withTape ? &add<hba::kit::Tape>(context, 1, "Cutoff") : nullptr) {}
    float narrowHeight(float) const override { return height_; }
    void resized() override {
        if (tape_ != nullptr)
            tape_->setBounds(px(20.0f), px(300.0f), width() - px(40.0f), px(60.0f));
    }
    const hba::kit::Tape& tape() const { return *tape_; }

  private:
    float height_;
    hba::kit::Tape* tape_;
};

} // namespace

TEST_CASE("A finger on no control scrolls a narrow column, and the top stays put", "[kit][touch]") {
    PairModel model;
    Context context{model};
    hba::kit::Shell shell{context, 800.0f, 600.0f};
    ColumnPanel top(context, 50.0f, false), body(context, 900.0f, true), foot(context, 300.0f, false);
    shell.place(&top, {0.0f, 0.0f, 800.0f, 50.0f});
    shell.place(&body, {0.0f, 50.0f, 800.0f, 450.0f});
    shell.place(&foot, {0.0f, 500.0f, 800.0f, 100.0f});
    shell.host().setNarrow({{&top, [&](float w) { return top.narrowHeight(w); }},
                            {&body, [&](float w) { return body.narrowHeight(w); }},
                            {&foot, [&](float w) { return foot.narrowHeight(w); }}});
    shell.finish();
    shell.setTouch(true);

    // Wider than kNarrowBelow, the design whole; narrower, the column.
    shell.openOffscreen(800, 600);
    CHECK_FALSE(shell.host().isNarrow());
    shell.openOffscreen(400, 600);
    REQUIRE(shell.host().isNarrow());
    CHECK(context.narrow);
    CHECK(context.scale == hba::ui::narrowScale(400.0f));
    const float s = context.scale;

    // Dragged up from a place with no control near it, the column follows the finger; the top stays.
    const float x = 200.0f / s, y = 400.0f / s;
    shell.finger(1, Pointer::down, x, y);
    shell.finger(1, Pointer::drag, x, y - 150.0f / s);
    shell.finger(1, Pointer::up, x, y - 150.0f / s);
    CHECK(shell.host().scrolled() == 150.0f);
    CHECK(top.y() == 0.0f);
    CHECK(body.y() == std::round(50.0f * s) - 150.0f);
    CHECK(model.begun == std::array{0, 0});

    // A finger on a control moves the control, and the column stays where it was.
    const visage::Point onTape = body.tape().positionInWindow() + visage::Point{40.0f, body.tape().height() * 0.5f};
    shell.finger(2, Pointer::down, onTape.x / s, onTape.y / s);
    shell.finger(2, Pointer::drag, (onTape.x + 100.0f) / s, (onTape.y - 100.0f) / s);
    shell.finger(2, Pointer::up, (onTape.x + 100.0f) / s, (onTape.y - 100.0f) / s);
    shell.advance(120);
    CHECK(model.begun == std::array{0, 1});
    CHECK(model.open == std::array{0, 0});
    CHECK(shell.host().scrolled() == 150.0f);

    // It scrolls no further than its end.
    shell.host().scrollBy(10000.0f);
    CHECK(shell.host().scrolled() == std::round(50.0f * s) + std::round(900.0f * s) + std::round(300.0f * s) - 600.0f);
    shell.release();
}
