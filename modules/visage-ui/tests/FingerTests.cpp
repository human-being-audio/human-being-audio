// SPDX-License-Identifier: GPL-3.0-or-later
// A touch screen's fingers, played by the rules the iPad runs (hba/ui/touch_router.h, through Shell::finger): each
// presses a control of its own, so two controls move at once, each inside its own gesture; a finger that lands on a
// control already pressed does nothing; a finger lands on a control within reach; held still it opens the control's
// menu; two quick taps from any fingers are a double-click; a control that takes many fingers takes each.
#include <hba/kit/controls.h>
#include <hba/kit/finger_row.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/library.h>
#include <hba/kit/mod.h>
#include <hba/kit/motion.h>
#include <hba/kit/pads.h>
#include <hba/kit/page.h>
#include <hba/kit/shell.h>
#include <hba/kit/touch.h>
#include <hba/kit/voicing.h>

#include <hba/ui/controls.h>
#include <hba/ui/menu.h>
#include <hba/ui/touch_router.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using hba::kit::Context;
using Pointer = hba::kit::Shell::Pointer;

// Two parameters, and how many gestures each has open.
class PairModel : public hba::kit::Model {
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

TEST_CASE("A finger held on a value typed in place opens its menu and no text field", "[kit][touch]") {
    PairModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 300.0f);
    hba::kit::Page page(context, "Voice", [] { return std::string(); });
    hba::kit::Voicing voicing;
    voicing.refPitch = 0;
    hba::kit::voicingColumn(page, voicing);
    shell.place(&page, {0.0f, 0.0f, 800.0f, 300.0f});
    shell.finish();
    int fields = 0;
    context.editText = [&](auto&&...) { ++fields; };
    shell.openOffscreen(800, 300);
    shell.setTouch(true);
    shell.advance(2);
    REQUIRE(page.children().size() == 1);
    const visage::Frame& pitch = *page.children().front();
    const auto at = pitch.positionInWindow() + visage::Point(pitch.width() * 0.5f, pitch.height() * 0.5f);

    shell.finger(1, Pointer::down, at.x, at.y);
    shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds * 1.5));
    CHECK(shell.offers("Reset to default").has_value());
    shell.finger(1, Pointer::up, at.x, at.y);
    CHECK(fields == 0);

    shell.finger(2, Pointer::down, 5.0f, 295.0f); // closes the menu
    shell.finger(2, Pointer::up, 5.0f, 295.0f);
    shell.advance(frames(1.0));
    shell.finger(1, Pointer::down, at.x, at.y);
    shell.finger(1, Pointer::up, at.x, at.y);
    CHECK(fields == 1);
    CHECK(model.open == std::array{0, 0});
    shell.release();
}

TEST_CASE("A finger held on a Touch Play chip opens its menu and leaves it as it was", "[kit][touch]") {
    using Audition = hba::kit::TouchAudition;
    // Not every stage hands the audition a chip's release, so this one hands it none.
    struct Stage final : visage::Frame {
        explicit Stage(Context& c) : context(c) {}
        void mouseDown(const visage::MouseEvent& e) override {
            play.chipDown(e.position.x < 100.0f ? Audition::Chip::play : Audition::Chip::hold, e, context, *this);
        }
        Context& context;
        Audition play{context.model, {.touchPlay = 1}, [](bool, int) {}};
    };
    PairModel model;
    model.values[1] = 0.0f;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    Stage stage(context);
    shell.place(&stage, {0.0f, 0.0f, 800.0f, 200.0f});
    shell.finish();
    shell.openOffscreen(800, 200);
    shell.setTouch(true);

    shell.finger(1, Pointer::down, 50.0f, 50.0f);
    shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds * 1.5));
    CHECK(shell.offers("Reset to default").has_value());
    CHECK(model.values[1] == 0.0f);
    shell.finger(1, Pointer::up, 50.0f, 50.0f);
    CHECK(model.values[1] == 0.0f);
    CHECK(model.begun[1] == 0);

    shell.finger(2, Pointer::down, 790.0f, 190.0f); // closes the menu
    shell.finger(2, Pointer::up, 790.0f, 190.0f);
    for (const float on : {1.0f, 0.0f}) { // a tap flips it once
        shell.advance(frames(1.0));
        shell.finger(1, Pointer::down, 50.0f, 50.0f);
        shell.finger(1, Pointer::up, 50.0f, 50.0f);
        CHECK(model.values[1] == on);
    }

    // HOLD that no parameter backs has no menu to wait for.
    shell.finger(1, Pointer::down, 150.0f, 50.0f);
    CHECK(stage.play.held());
    shell.finger(1, Pointer::up, 150.0f, 50.0f);
    CHECK(stage.play.held());

    // A pointer's press acts at once.
    shell.setTouch(false);
    shell.pointer(Pointer::move, 50.0f, 50.0f);
    shell.pointer(Pointer::down, 50.0f, 50.0f);
    CHECK(model.values[1] == 1.0f);
    shell.pointer(Pointer::up, 50.0f, 50.0f);
    CHECK(model.values[1] == 1.0f);
    stage.play.silence();
    shell.release();
}

TEST_CASE("A finger resting where a press jumps to it opens the menu and moves nothing", "[kit][touch]") {
    PairModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 400.0f);
    hba::kit::Tape tape(context, 1, "Cutoff");
    hba::kit::Graph graph(context);
    hba::kit::Graph::Handle handle;
    handle.name = "Cutoff";
    handle.x = 1;
    handle.follow = true;
    graph.addHandle(std::move(handle));
    hba::kit::DragPad pad(context, [] { return std::optional(1); }, nullptr);
    pad.setAbsoluteX([](float x) { return x; });
    shell.place(&tape, {0.0f, 0.0f, 400.0f, 60.0f});
    shell.place(&graph, {0.0f, 100.0f, 400.0f, 100.0f});
    shell.place(&pad, {0.0f, 250.0f, 400.0f, 100.0f});
    shell.finish();
    shell.openOffscreen(800, 400);
    shell.setTouch(true);
    const auto [x, y] = GENERATE(std::pair{30.0f, 50.0f}, std::pair{100.0f, 150.0f}, std::pair{100.0f, 300.0f});
    CAPTURE(y);

    shell.finger(1, Pointer::down, x, y);
    shell.finger(1, Pointer::drag, x + 3.0f, y); // no finger is quite still
    shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds * 1.5));
    CHECK(shell.offers("Reset to default").has_value());
    CHECK(model.values[1] == 0.5f);
    CHECK(model.open[1] == 0);
    shell.finger(1, Pointer::up, x + 3.0f, y);
    CHECK(model.values[1] == 0.5f);
    shell.finger(2, Pointer::down, 790.0f, 390.0f); // closes the menu
    shell.finger(2, Pointer::up, 790.0f, 390.0f);
    shell.advance(frames(1.0));

    // A tap brings the value to it, and so does a drag.
    shell.finger(1, Pointer::down, x, y);
    shell.finger(1, Pointer::up, x, y);
    CHECK(model.values[1] < 0.4f);
    CHECK(model.open[1] == 0);
    shell.advance(frames(1.0));
    shell.finger(1, Pointer::down, x, y);
    shell.finger(1, Pointer::drag, x + 200.0f, y);
    CHECK(model.values[1] > 0.6f);
    shell.finger(1, Pointer::up, x + 200.0f, y);
    CHECK(model.values[1] > 0.6f);
    CHECK(model.open[1] == 0);

    // Two taps put it back.
    shell.advance(frames(1.0));
    for (int tap = 0; tap < 2; ++tap) {
        shell.finger(1, Pointer::down, x, y);
        shell.finger(1, Pointer::up, x, y);
    }
    CHECK(model.values[1] == 0.5f);
    CHECK(model.open[1] == 0);

    // A pointer's press acts at once.
    shell.setTouch(false);
    shell.pointer(Pointer::move, x, y);
    shell.pointer(Pointer::down, x, y);
    CHECK(model.values[1] < 0.4f);
    shell.pointer(Pointer::up, x, y);
    shell.release();
}

TEST_CASE("A finger holds a Touch Play note for as long as it rests, and the stage's menu when the note is off",
          "[kit][touch]") {
    struct Stage final : visage::Frame {
        explicit Stage(Context& c) : context(c) {}
        void mouseDown(const visage::MouseEvent& e) override {
            if (e.shouldTriggerPopup())
                hba::kit::showControlMenu(context, *this, 0, e.position);
            else
                play.press();
        }
        void mouseUp(const visage::MouseEvent& e) override { play.mouseUp(e); }
        Context& context;
        std::vector<bool> heard;
        hba::kit::TouchAudition play{context.model, {.touchPlay = 1}, [this](bool on, int) { heard.push_back(on); }};
    };
    PairModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    Stage stage(context);
    shell.place(&stage, {0.0f, 0.0f, 800.0f, 200.0f});
    shell.finish();
    shell.openOffscreen(800, 200);
    shell.setTouch(true);

    model.values[1] = 1.0f;
    shell.finger(1, Pointer::down, 50.0f, 50.0f);
    shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds * 4.0));
    CHECK(stage.heard == std::vector{true});
    CHECK_FALSE(shell.offers("Reset to default").has_value());
    shell.finger(1, Pointer::up, 50.0f, 50.0f);
    CHECK(stage.heard == std::vector{true, false});

    model.values[1] = 0.0f;
    shell.advance(frames(1.0));
    shell.finger(1, Pointer::down, 50.0f, 50.0f);
    shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds * 1.5));
    CHECK(shell.offers("Reset to default").has_value());
    CHECK(stage.heard == std::vector{true, false});
    shell.finger(1, Pointer::up, 50.0f, 50.0f);
    shell.release();
}

TEST_CASE("A tap beside a small button with a second action presses it", "[kit][touch]") {
    PairModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    int clicks = 0;
    hba::kit::TextButton button(context, "A", [&] { ++clicks; });
    button.setOnRightClick([] {});
    shell.place(&button, {100.0f, 80.0f, 20.0f, 20.0f});
    shell.finish();
    shell.openOffscreen(800, 200);
    shell.setTouch(true);

    shell.finger(1, Pointer::down, 110.0f, 70.0f);
    shell.finger(1, Pointer::up, 111.0f, 70.0f);
    CHECK(clicks == 1);
    shell.advance(frames(1.0));
    shell.finger(1, Pointer::down, 110.0f, 90.0f);
    shell.finger(1, Pointer::drag, 110.0f, 150.0f);
    shell.finger(1, Pointer::up, 110.0f, 150.0f);
    CHECK(clicks == 1);
    shell.release();
}

TEST_CASE("A control that keeps to its row leaves a surface beside it its edge", "[kit][touch]") {
    struct Word final : visage::Frame, hba::ui::KeepsToRow {
        Word() { setAcceptsKeystrokes(true); }
        void mouseDown(const visage::MouseEvent&) override { ++presses; }
        int presses = 0;
    };
    struct Card final : visage::Frame {
        void mouseDown(const visage::MouseEvent&) override { ++presses; }
        int presses = 0;
    };
    PairModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    Card card;
    Word word;
    shell.place(&card, {100.0f, 20.0f, 200.0f, 60.0f});
    shell.place(&word, {180.0f, 94.0f, 46.0f, 24.0f}); // 14 below the card
    shell.finish();
    shell.openOffscreen(800, 200);
    shell.setTouch(true);

    shell.finger(1, Pointer::down, 200.0f, 78.0f); // 16 from the word, inside the card
    shell.finger(1, Pointer::up, 200.0f, 78.0f);
    CHECK(card.presses == 1);
    CHECK(word.presses == 0);
    shell.advance(frames(1.0));
    shell.finger(1, Pointer::down, 200.0f, 85.0f); // in the word's square
    shell.finger(1, Pointer::up, 200.0f, 85.0f);
    CHECK(word.presses == 1);
    shell.advance(frames(1.0));
    shell.finger(1, Pointer::down, 240.0f, 106.0f); // 14 along the row
    shell.finger(1, Pointer::up, 240.0f, 106.0f);
    CHECK(word.presses == 2);
    shell.release();
}

TEST_CASE("A place that keeps to its square leaves a tap beside it to the surface", "[kit][touch]") {
    struct Surface final : visage::Frame {
        void mouseDown(const visage::MouseEvent& e) override { at = e.position; }
        visage::Point at{};
    };
    PairModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    Surface surface;
    hba::kit::BarHotspot wide(context, [] { return std::string("Depth"); }, [] {});
    hba::kit::BarHotspot small(context, [] { return std::string("Dot"); }, [] {});
    surface.addChild(&wide);
    surface.addChild(&small);
    shell.place(&surface, {100.0f, 20.0f, 600.0f, 160.0f});
    shell.finish();
    shell.openOffscreen(800, 200);
    wide.setBounds(100.0f, 40.0f, 60.0f, 60.0f);
    small.setBounds(400.0f, 60.0f, 10.0f, 10.0f);
    shell.setTouch(true);

    const auto tap = [&](float x, float y) { // where the surface was told of it
        shell.advance(frames(1.0));
        shell.finger(1, Pointer::down, 100.0f + x, 20.0f + y);
        shell.finger(1, Pointer::up, 100.0f + x, 20.0f + y);
        return surface.at.x;
    };
    CHECK(std::abs(tap(98.0f, 70.0f) - 98.0f) < 0.01f); // 2 to the left: not pulled in
    CHECK(std::abs(tap(162.0f, 70.0f) - 162.0f) < 0.01f);
    CHECK(std::abs(tap(130.0f, 70.0f) - 130.0f) < 0.01f);
    CHECK(std::abs(tap(384.0f, 65.0f) - 400.5f) < 0.01f); // in the small one's square of 46
    CHECK(std::abs(tap(380.0f, 65.0f) - 380.0f) < 0.01f); // beside that square
    shell.release();
}

TEST_CASE("A finger that rests on a bar with no menu keeps its press, and beside the bar opens the menu",
          "[kit][touch]") {
    struct Surface final : visage::Frame {
        void mouseDown(const visage::MouseEvent& e) override { ++(e.isRightButton() ? menus : presses); }
        void mouseUp(const visage::MouseEvent& e) override { cancels += e.isCancelled() ? 1 : 0; }
        int presses = 0, menus = 0, cancels = 0;
    };
    PairModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    Surface surface;
    hba::kit::BarHotspot bar(context, [] { return std::string("Depth"); }, [] {});
    surface.addChild(&bar);
    shell.place(&surface, {100.0f, 20.0f, 600.0f, 160.0f});
    shell.finish();
    shell.openOffscreen(800, 200);
    bar.setBounds(100.0f, 40.0f, 60.0f, 60.0f);
    shell.setTouch(true);

    shell.finger(1, Pointer::down, 230.0f, 90.0f);
    shell.advance(frames(2.0));
    CHECK(surface.presses == 1);
    CHECK(surface.menus == 0);
    CHECK(surface.cancels == 0);
    shell.finger(1, Pointer::up, 230.0f, 90.0f);
    shell.advance(frames(1.0));
    shell.finger(1, Pointer::down, 500.0f, 90.0f);
    shell.advance(frames(2.0));
    CHECK(surface.menus == 1);
    CHECK(surface.cancels == 1);
    shell.finger(1, Pointer::up, 500.0f, 90.0f);
    shell.release();
}

TEST_CASE("Tokens that wrap in a frame set for the pointer's rows all stay in it", "[kit][touch]") {
    PairModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    int picked = -1;
    hba::kit::ChoiceRow row(
        context, [] { return std::vector<std::string>{"First", "Second", "Third", "Fourth"}; }, [&] { return picked; },
        [&](int index) { picked = index; }, 12.0f, 18.0f, 24.0f);
    shell.place(&row, {100.0f, 60.0f, 110.0f, 54.0f}); // two lines
    shell.finish();
    shell.openOffscreen(800, 200);
    shell.setTouch(true);
    shell.advance(2);

    REQUIRE(row.preferredHeight(110.0f) > 54.0f); // what it asks for with fingers, a square apart
    shell.advance(2);
    shell.finger(1, Pointer::down, 110.0f, 105.0f);
    shell.finger(1, Pointer::up, 110.0f, 105.0f);
    CHECK(picked >= 2);
    for (const auto* child : row.children())
        CHECK(child->y() + child->height() <= row.height() + 0.01f);
    shell.advance(frames(1.0));
    shell.finger(1, Pointer::down, 110.0f, 66.0f);
    shell.finger(1, Pointer::up, 110.0f, 66.0f);
    CHECK(picked == 0);
    shell.release();
}

// One modulator and 36 saved shapes: six rows in the browser, which shows a finger four.
class ShapeModel final : public PairModel {
  public:
    ShapeModel() {
        for (int i = 0; i < 36; ++i) {
            hba::kit::Shape shape;
            shape.name = "Saved " + std::to_string(i);
            shape.curve.count = 2;
            shape.curve.points[0] = {.x = 0.0f, .y = 0.0f};
            shape.curve.points[1] = {.x = 1.0f, .y = 0.025f * static_cast<float>(i)};
            saved.push_back(shape);
        }
    }
    int curveCount() const override { return 1; }
    hba::dsp::Curve curve(int) const override { return played; }
    void setCurve(int, const hba::dsp::Curve& curve) override {
        played = curve;
        ++picks;
    }
    std::vector<hba::kit::Shape> userShapes() const override { return saved; }
    hba::kit::ShapeLibrary shapeLibrary() const override { return {saved, stars}; }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override {
        saved = library.shapes;
        stars = library.favourites;
        return true;
    }

    std::vector<hba::kit::Shape> saved;
    std::vector<std::string> stars;
    hba::dsp::Curve played{};
    int picks = 0;
};

TEST_CASE("A finger scrolls the shape browser to a saved shape below its last row, and picks as it lifts",
          "[kit][touch]") {
    ShapeModel model;
    Context context(model);
    context.touch = true;
    hba::kit::Shell shell(context, 1280.0f, 400.0f);
    hba::kit::Page page(context, "Motion", [] { return std::string("One"); });
    const auto parts = hba::kit::addMotion(page, 0);
    shell.place(&page, {0.0f, 0.0f, 1280.0f, 400.0f});
    shell.finish();
    shell.openOffscreen(1280, 400);
    shell.setTouch(true);
    parts.browser->setVisible(true);
    shell.advance(2);

    const auto tap = [&](float x, float y) {
        shell.finger(1, Pointer::down, x, y);
        shell.finger(1, Pointer::up, x, y);
        shell.advance(frames(1.0));
    };
    tap(270.0f, 240.0f); // the player's own shapes, the last bank
    REQUIRE(model.picks == 0);

    shell.finger(1, Pointer::down, 440.0f, 340.0f);
    for (float y = 320.0f; y >= 100.0f; y -= 20.0f)
        shell.finger(1, Pointer::drag, 440.0f, y);
    shell.finger(1, Pointer::up, 440.0f, 100.0f);
    shell.advance(frames(1.0));
    CHECK(model.picks == 0);

    shell.finger(1, Pointer::down, 1150.0f, 300.0f); // the last of the sixth row, now the fourth shown
    CHECK(model.picks == 0);
    shell.finger(1, Pointer::up, 1150.0f, 300.0f);
    CHECK(model.picks == 1);
    CHECK(model.played == model.saved.back().curve);
    shell.release();
}

TEST_CASE("A finger stars a shape from anywhere in a square round its star, and plays it from beside that",
          "[kit][touch]") {
    ShapeModel model;
    Context context(model);
    context.touch = true;
    hba::kit::Shell shell(context, 1280.0f, 400.0f);
    hba::kit::Page page(context, "Motion", [] { return std::string("One"); });
    const auto parts = hba::kit::addMotion(page, 0);
    shell.place(&page, {0.0f, 0.0f, 1280.0f, 400.0f});
    shell.finish();
    shell.openOffscreen(1280, 400);
    shell.setTouch(true);
    parts.browser->setVisible(true);
    shell.advance(2);

    const auto tap = [&](float x, float y) {
        shell.finger(1, Pointer::down, x, y);
        shell.finger(1, Pointer::up, x, y);
        shell.advance(frames(1.0));
    };
    const std::string first =
        std::string(hba::kit::factoryBanks()[0].name) + "/" + hba::kit::factoryBanks()[0].shapes[0].name;
    // The first tile stands from 372 to 503 across and from 60 down: its star's middle is at 493, 70.
    constexpr float kStarX = 493.0f, kStarY = 70.0f, kReach = 21.0f;
    for (const auto& [x, y] : {std::pair{kStarX - kReach, kStarY + kReach}, std::pair{kStarX + kReach, kStarY},
                               std::pair{kStarX, kStarY + kReach}, std::pair{kStarX, kStarY - kReach}}) {
        INFO("at " << x << ", " << y);
        tap(x, y);
        CHECK(model.stars == std::vector<std::string>{first});
        tap(x, y);
        CHECK(model.stars.empty());
    }
    CHECK(model.picks == 0);

    tap(kStarX - 30.0f, kStarY + 10.0f);
    CHECK(model.stars.empty());
    CHECK(model.picks == 1);

    // A pointer's star is only the tile's own corner, and its tiles start at 44: beside it the next tile plays.
    shell.setTouch(false);
    shell.advance(2);
    const std::string second =
        std::string(hba::kit::factoryBanks()[0].name) + "/" + std::string(hba::kit::factoryBanks()[0].shapes[1].name);
    constexpr float kNextStarX = kStarX + 143.0f, kPointerStarY = 54.0f;
    for (const float x : {kNextStarX - kReach, kNextStarX}) {
        shell.pointer(Pointer::down, x, kPointerStarY);
        shell.pointer(Pointer::up, x, kPointerStarY);
        shell.advance(frames(1.0));
    }
    CHECK(model.picks == 2);
    CHECK(model.stars == std::vector<std::string>{second});
    shell.release();
}

namespace {

// The Motion page's shape strip and its browser in a deck as tall as fingers get, the browser open or shut.
struct ShapePage {
    // In a window of `points` across, a deck `tall` design pixels tall.
    explicit ShapePage(bool open, bool touch = true, int points = 1280, float tall = 391.0f)
        : shell(context, 1280.0f, tall) {
        context.touch = touch;
        shell.place(&page, {0.0f, 0.0f, 1280.0f, tall});
        shell.finish();
        shell.openOffscreen(points, static_cast<int>(tall * static_cast<float>(points) / 1280.0f));
        parts.browser->setVisible(open);
        shell.advance(2);
        context.editText = [this](visage::Frame&, float, float, float, float, const std::string& text, float,
                                  const std::function<void(const std::string&)>& done, bool) {
            ++asked;
            done(text);
        };
    }
    ~ShapePage() { shell.release(); }

    void tap(float x, float y) {
        shell.finger(1, Pointer::down, x, y);
        shell.finger(1, Pointer::up, x, y);
        shell.advance(frames(1.0));
    }
    void hold(float x, float y) {
        shell.finger(1, Pointer::down, x, y);
        shell.advance(frames(1.0));
        shell.finger(1, Pointer::up, x, y);
        shell.advance(frames(1.0));
    }
    void slide(float x, float y, float toX, float toY) {
        shell.finger(1, Pointer::down, x, y);
        shell.finger(1, Pointer::drag, toX, toY);
        shell.finger(1, Pointer::up, toX, toY);
        shell.advance(frames(1.0));
    }

    ShapeModel model;
    Context context{model};
    hba::kit::Shell shell;
    hba::kit::Page page{context, "Motion", [] { return std::string("One"); }};
    hba::kit::MotionParts parts = hba::kit::addMotion(page, 0);
    int asked = 0; // how often a shape's name was asked for
};

} // namespace

TEST_CASE("A finger opens each shape bank from anywhere in a square round its name", "[kit][touch]") {
    ShapePage editor(true);
    const auto& banks = hba::kit::factoryBanks();
    // Three columns 90 apart from 60, four rows 46 apart from 84: the last two banks are the player's.
    const auto n = static_cast<int>(banks.size());
    REQUIRE(n == 10);
    for (int b = 0; b < n; ++b) {
        const float x = 60.0f + 90.0f * static_cast<float>(b / 4), y = 84.0f + 46.0f * static_cast<float>(b % 4);
        for (const auto& [dx, dy] : {std::pair{10.0f, 2.0f}, std::pair{80.0f, 44.0f}}) {
            INFO(banks[static_cast<std::size_t>(b)].name << " at " << dx << ", " << dy);
            editor.tap(100.0f, b == 0 ? 145.0f : 100.0f); // another bank first
            editor.tap(x + dx, y + dy);
            editor.tap(430.0f, 90.0f); // the first shape shown
            CHECK(editor.model.played == banks[static_cast<std::size_t>(b)].shapes.front().curve);
        }
    }
    // A shape's own left edge is the shape's, not the nearest bank's.
    editor.tap(100.0f, 100.0f);
    const int picks = editor.model.picks;
    editor.tap(374.0f, 100.0f);
    CHECK(editor.model.picks == picks + 1);
    CHECK(editor.model.played == banks.front().shapes.front().curve);
}

TEST_CASE("A finger saves a shape and closes the browser from anywhere in a square round the word", "[kit][touch]") {
    ShapePage editor(true);
    const auto saved = editor.model.saved.size();
    editor.tap(1070.0f, 3.0f);
    CHECK(editor.asked == 1);
    editor.tap(1130.0f, 45.0f);
    CHECK(editor.asked == 2);
    CHECK(editor.model.saved.size() == saved + 2);

    // One that slides off the word does nothing.
    editor.shell.finger(1, Pointer::down, 1190.0f, 24.0f);
    CHECK(editor.parts.browser->isVisible());
    editor.shell.finger(1, Pointer::drag, 1190.0f, 200.0f);
    editor.shell.finger(1, Pointer::up, 1190.0f, 200.0f);
    CHECK(editor.parts.browser->isVisible());

    for (const float y : {3.0f, 45.0f}) {
        editor.parts.browser->setVisible(true);
        editor.shell.advance(2);
        editor.tap(1165.0f, y);
        CHECK_FALSE(editor.parts.browser->isVisible());
    }
    CHECK(editor.model.picks == 0);
}

TEST_CASE("The shape browser covers the whole of a page grown for fingers", "[kit][touch]") {
    CHECK(ShapePage(true).parts.browser->height() == 391.0f);
    CHECK(ShapePage(true, false).parts.browser->height() == 281.0f);
}

TEST_CASE("A finger steps, stars, saves and browses shapes from squares on the strip", "[kit][touch]") {
    ShapePage editor(false);
    // The strip stands at 924, 191, 296 across: the arrows' and the name's row from 197 down, SAVE's, BROWSE's and the
    // star's from 243, each 46.
    const auto& basics = hba::kit::factoryBanks().front();
    editor.tap(1176.0f, 199.0f); // next, from the top left of its square
    CHECK(editor.model.played == basics.shapes[0].curve);
    editor.tap(1218.0f, 241.0f);
    CHECK(editor.model.played == basics.shapes[1].curve);
    editor.tap(926.0f, 241.0f); // previous
    CHECK(editor.model.played == basics.shapes[0].curve);
    editor.tap(1176.0f, 245.0f); // the star
    CHECK(editor.model.stars.size() == 1);
    editor.tap(1218.0f, 287.0f);
    CHECK(editor.model.stars.empty());

    editor.tap(926.0f, 287.0f); // SAVE
    CHECK(editor.asked == 1);
    CHECK_FALSE(editor.parts.browser->isVisible());
    for (const auto& [x, y] : {std::pair{990.0f, 245.0f}, std::pair{1050.0f, 287.0f}, std::pair{1050.0f, 220.0f}}) {
        INFO("browse at " << x << ", " << y);
        editor.tap(x, y);
        CHECK(editor.parts.browser->isVisible());
        editor.parts.browser->setVisible(false);
        editor.shell.advance(2);
    }
}

TEST_CASE("A finger held or slid on the shape strip and browser's words presses none of them", "[kit][touch]") {
    ShapePage editor(false);
    const auto untouched = [&] {
        return editor.model.picks == 0 && editor.model.stars.empty() && editor.asked == 0 &&
               !editor.parts.browser->isVisible();
    };
    for (const auto& [x, y] : {std::pair{940.0f, 220.0f}, std::pair{1070.0f, 220.0f}, std::pair{1190.0f, 220.0f},
                               std::pair{940.0f, 265.0f}, std::pair{1020.0f, 265.0f}}) {
        INFO("the strip at " << x << ", " << y);
        editor.hold(x, y);
        CHECK(untouched());
        editor.slide(x, y, x < 1100.0f ? x + 120.0f : x - 120.0f, y);
        CHECK(untouched());
    }

    editor.parts.browser->setVisible(true);
    editor.shell.advance(2);
    editor.hold(1090.0f, 24.0f); // Save shape
    CHECK(editor.asked == 0);
    editor.hold(1190.0f, 24.0f); // Done
    CHECK(editor.parts.browser->isVisible());
    editor.hold(100.0f, 200.0f); // a bank: the first still shows
    editor.tap(430.0f, 90.0f);
    CHECK(editor.model.played == hba::kit::factoryBanks().front().shapes.front().curve);
}

TEST_CASE("The shape strip's squares keep apart and in the page at every size", "[kit][touch]") {
    // Decks as tall as fingers get and as tall as a pointer's, from an iPad's landscape to a phone's width.
    for (const float tall : {391.0f, 281.0f})
        for (const int points : {1194, 1133, 834, 744, 590, 375}) {
            INFO(points << " points across, " << tall << " tall");
            ShapePage editor(false, true, points, tall);
            editor.shell.advance(2);
            editor.tap(1190.0f, 191.0f + 29.0f); // a shape of a bank, which has a star
            REQUIRE(editor.model.picks == 1);
            const auto& strip = *editor.parts.strip;
            CHECK(strip.y() + strip.height() <= editor.page.height() + 1.0f);
            const auto& words = strip.children();
            REQUIRE(words.size() == 6);
            for (std::size_t i = 0; i < words.size(); ++i) {
                const auto& a = *words[i];
                INFO(a.name());
                CHECK(a.isVisible());
                CHECK(a.x() >= 0.0f);
                CHECK(a.x() + a.width() <= strip.width() + 1.0f);
                CHECK(a.y() + a.height() <= strip.height() + 1.0f);
                if (tall > 300.0f && points >= 744) {
                    CHECK(a.width() >= 44.0f);
                    CHECK(a.height() >= 44.0f);
                }
                CHECK(a.width() >= 22.0f * editor.context.scale); // never less than a pointer's arrow
                for (std::size_t j = i + 1; j < words.size(); ++j) {
                    const auto& b = *words[j];
                    const bool apart = a.x() + a.width() <= b.x() + 1.0f || b.x() + b.width() <= a.x() + 1.0f ||
                                       a.y() + a.height() <= b.y() + 1.0f || b.y() + b.height() <= a.y() + 1.0f;
                    CHECK(apart);
                }
            }
        }
}

TEST_CASE("The shape browser's last row stays in reach when the window changes shape", "[kit][touch]") {
    ShapePage editor(true);
    editor.page.setBounds(0.0f, 0.0f, editor.page.width(), 291.0f);
    editor.shell.advance(2);
    editor.tap(250.0f, 224.0f); // the player's own shapes, more rows than show
    for (int i = 0; i < 6; ++i)
        editor.slide(440.0f, 250.0f, 440.0f, 80.0f);
    REQUIRE(editor.model.picks == 0);
    editor.page.setBounds(0.0f, 0.0f, editor.page.width(), 391.0f);
    editor.shell.advance(frames(1.0));
    editor.tap(1150.0f, 60.0f + 3.0f * 74.0f + 20.0f); // the last of the fourth row shown
    CHECK(editor.model.picks == 1);
    CHECK(editor.model.played == editor.model.saved.back().curve);
}

TEST_CASE("A finger that scrolls a narrow column over the shape browser or strip chooses nothing in it",
          "[kit][touch]") {
    const bool open = GENERATE(true, false); // the browser, or the strip that opens it
    ShapeModel model;
    Context context(model);
    hba::kit::Shell shell(context, 1280.0f, 400.0f);
    hba::kit::Page page(context, "Motion", [] { return std::string("One"); });
    const auto parts = hba::kit::addMotion(page, 0);
    ColumnPanel top(context, 50.0f, false);
    shell.place(&top, {0.0f, 0.0f, 1280.0f, 50.0f});
    shell.place(&page, {0.0f, 50.0f, 1280.0f, 350.0f});
    shell.host().setNarrow(
        {{&top, [&](float w) { return top.narrowHeight(w); }}, {&page, [&](float w) { return page.narrowHeight(w); }}});
    shell.finish();
    shell.setTouch(true);
    shell.openOffscreen(400, open ? 600 : 400);
    REQUIRE(context.narrow);
    context.relayout = [&] { shell.host().relayoutAll(); };
    parts.browser->setVisible(open);
    shell.advance(2);

    const float s = context.scale;
    // Up the column from the middle of a shape, or from the foot of BROWSE, short enough to lift on the strip.
    if (!open) {
        shell.host().scrollBy(parts.strip->positionInWindow().y - 300.0f);
        shell.advance(2);
    }
    const auto strip = parts.strip->positionInWindow();
    const float x = open ? 100.0f : strip.x + 80.0f;
    const float y = open ? 520.0f : strip.y + parts.strip->height() - 8.0f, reach = open ? 100.0f : 40.0f;
    const float before = shell.host().scrolled();
    shell.finger(1, Pointer::down, x / s, y / s);
    for (float dy = 10.0f; dy <= reach; dy += 10.0f)
        shell.finger(1, Pointer::drag, x / s, (y - dy) / s);
    shell.finger(1, Pointer::up, x / s, (y - reach) / s);
    shell.advance(frames(1.0));
    CHECK(shell.host().scrolled() > before);
    CHECK(model.picks == 0);
    CHECK(parts.browser->isVisible() == open);
    shell.release();
}

// Eight presets, two rows of four, and the favourites a player keeps.
class PresetModel final : public PairModel {
  public:
    std::vector<hba::kit::PresetInfo> presets() const override {
        std::vector<hba::kit::PresetInfo> list;
        for (int i = 0; i < 8; ++i)
            list.push_back({.name = "Preset " + std::to_string(i), .category = "Keys"});
        return list;
    }
    void loadPreset(int index) override { loaded = index; }
    std::vector<std::string> favourites() const override { return stars; }
    bool setFavourites(const std::vector<std::string>& keys) override {
        stars = keys;
        return true;
    }

    std::vector<std::string> stars;
    int loaded = -1;
};

TEST_CASE("A finger stars a preset from anywhere in a square round its star, and loads it from its name",
          "[kit][touch]") {
    PresetModel model;
    Context context(model);
    hba::kit::Shell shell(context, 1280.0f, 400.0f);
    const auto library = hba::kit::makeLibrary(context);
    shell.place(library.get(), {0.0f, 0.0f, 1280.0f, 400.0f});
    shell.finish();
    shell.openOffscreen(1280, 400);
    shell.setTouch(true);
    shell.advance(4);

    const auto tap = [&](float x, float y) {
        shell.finger(1, Pointer::down, x, y);
        shell.finger(1, Pointer::up, x, y);
        shell.advance(frames(1.0));
    };
    constexpr float kStarX = 564.0f, kRow = 74.0f; // the second preset's
    for (const auto& [x, y] :
         {std::pair{kStarX - 21.0f, kRow}, std::pair{kStarX + 21.0f, kRow - 17.0f}, std::pair{kStarX, kRow + 17.0f}}) {
        INFO("at " << x << ", " << y);
        tap(x, y);
        CHECK(model.stars == std::vector<std::string>{"Keys/Preset 1"});
        tap(x, y);
        CHECK(model.stars.empty());
    }
    CHECK(model.loaded == -1);
    tap(kStarX - 100.0f, kRow);
    CHECK(model.loaded == 1);
    CHECK(model.stars.empty());
    shell.release();
}

TEST_CASE("A finger scrolls the shape shelf to its last shape, and only the rows it shows answer", "[kit][touch]") {
    ShapeModel model;
    Context context(model);
    hba::kit::Shell shell(context, 800.0f, 200.0f);
    const auto shelf = hba::kit::makeShapeShelf(context, 0);
    shell.place(shelf.get(), {0.0f, 0.0f, 800.0f, 152.0f});
    shell.finish();
    shell.openOffscreen(800, 200);
    shell.setTouch(true);
    shell.advance(2);

    const float column = 800.0f / 8.0f;
    const auto tap = [&](float x, float y) {
        shell.finger(1, Pointer::down, x, y);
        shell.finger(1, Pointer::up, x, y);
        shell.advance(2);
    };
    tap(0.5f * column, 130.0f); // under the second row
    CHECK(model.picks == 0);

    for (int drag = 0; drag < 12; ++drag) {
        shell.finger(1, Pointer::down, 0.5f * column, 100.0f);
        for (float y = 80.0f; y >= -40.0f; y -= 20.0f)
            shell.finger(1, Pointer::drag, 0.5f * column, y);
        shell.finger(1, Pointer::up, 0.5f * column, -40.0f);
        shell.advance(2);
    }
    CHECK(model.picks == 0);

    // The + that saves a shape stands last, so the last shape stands before it.
    const auto last = hba::kit::factoryShapes().size() + model.saved.size() - 1;
    const bool lastRow = last % 8 != 7;
    tap((static_cast<float>(last % 8) + 0.5f) * column, lastRow ? 84.0f : 38.0f);
    CHECK(model.picks == 1);
    CHECK(model.played == model.saved.back().curve);
    shell.release();
}

TEST_CASE("Words on a row meet, each a finger's square where the row has the width", "[kit][touch]") {
    constexpr float kSquare = hba::ui::TouchRouter::kSquare;
    const std::vector<float> words{14.0f, 15.0f, 80.0f, 12.0f};
    const hba::kit::FingerRow row{.gap = 10.0f};
    const auto across = [](const hba::kit::FingerCell& cell) { return cell.right - cell.left; };
    const float roomy = row.extent(words), tight = row.extent(words, 0.0f);

    for (const float width : {roomy, 0.5f * (roomy + tight), tight}) {
        const auto cells = row.fit(words, width);
        REQUIRE(cells.size() == words.size());
        CHECK(cells.front().x == 0.0f);
        CHECK(cells.back().x + words.back() <= width + 0.01f);
        for (std::size_t i = 0; i < cells.size(); ++i) {
            CHECK(across(cells[i]) >= words[i] + row.gap - 0.01f);
            CHECK(across(cells[i]) <= std::max(kSquare, words[i] + row.gap) + 0.01f);
            if (i > 0)
                CHECK(cells[i].left == cells[i - 1].right);
        }
        if (width == roomy)
            CHECK(across(cells.front()) == kSquare);
    }
    CHECK(row.fit({}, 100.0f).empty());
}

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
    CHECK(context.scale == hba::ui::narrowScale(400.0f, 600.0f));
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

namespace {

// A chooser of `options` models in a window of its own, with a button under where its menu opens.
struct MenuEditor {
    MenuEditor(int options, float width, float height, bool touch) : shell(context, width, height), count(options) {
        context.touch = touch;
        shell.place(&chooser, {40.0f, 10.0f, 160.0f, 44.0f});
        shell.place(&under, {40.0f, 60.0f, 160.0f, 44.0f});
        shell.place(&beside, {width - 60.0f, 10.0f, 50.0f, 44.0f});
        shell.finish();
        shell.openOffscreen(static_cast<int>(width), static_cast<int>(height));
    }
    ~MenuEditor() { shell.release(); }

    void tap(visage::Point at) {
        shell.finger(1, Pointer::down, at.x, at.y);
        shell.finger(1, Pointer::up, at.x, at.y);
    }
    hba::ui::Menu* menu() { return hba::ui::Menu::over(*shell.rootFrame().topParentFrame()); }
    // The middle of an option's row, in the window.
    static visage::Point row(const visage::PopupList& list, int option) {
        const auto y = static_cast<float>(list.yForIndex(option)) - list.yPosition() + rowHeight(list) * 0.5f;
        return list.positionInWindow() + visage::Point(30.0f, y);
    }
    static float rowHeight(const visage::PopupList& list) {
        return static_cast<float>(list.yForIndex(1) - list.yForIndex(0));
    }

    PairModel model;
    Context context{model};
    hba::kit::Shell shell;
    int count = 0, picked = 0, pressed = 0;
    hba::kit::SessionChooser chooser{context,
                                     "Filter",
                                     [this] { return count; },
                                     [](int i) { return "Model " + std::to_string(i); },
                                     [this] { return picked; },
                                     [this](int i) { picked = i; },
                                     ""};
    hba::kit::TextButton under{context, "Under", [this] { ++pressed; }};
    hba::kit::TextButton beside{context, "Beside", [this] { ++pressed; }};
};

} // namespace

TEST_CASE("A finger picks an option from an open menu", "[kit][touch][menu]") {
    MenuEditor editor(4, 800.0f, 400.0f, true);
    editor.tap({100.0f, 30.0f});
    REQUIRE(editor.menu() != nullptr);
    const auto& list = *editor.menu()->lists().front();
    CHECK(MenuEditor::rowHeight(list) >= hba::ui::TouchRouter::kTarget);

    // The row under the finger lights, and the finger can slide to another before it lifts.
    const auto first = MenuEditor::row(list, 1), second = MenuEditor::row(list, 2);
    editor.shell.finger(1, Pointer::down, first.x, first.y);
    CHECK(list.hoverIndex() == 1);
    editor.shell.finger(1, Pointer::drag, second.x, second.y);
    CHECK(list.hoverIndex() == 2);
    CHECK(editor.picked == 0);
    editor.shell.finger(1, Pointer::up, second.x, second.y);
    CHECK(editor.picked == 2);
    CHECK(editor.menu() == nullptr);
    CHECK(editor.pressed == 0);

    // The menu that closed is no longer in the way of what it covered.
    editor.tap({100.0f, 82.0f});
    CHECK(editor.pressed == 1);
}

TEST_CASE("A finger's press shows no focus ring", "[kit][touch]") {
    struct Control : visage::Frame {
        Control() { setAcceptsKeystrokes(true); }
        void focusChanged(bool focused, bool clicked) override {
            cue.changed(focused, clicked);
            presses += focused ? 1 : 0;
        }
        hba::ui::FocusVisibility cue;
        int presses = 0;
    };
    PairModel model;
    Context context(model);
    Control control;
    hba::kit::Shell shell(context, 400.0f, 400.0f);
    shell.place(&control, {100.0f, 100.0f, 60.0f, 60.0f});
    shell.finish();
    shell.openOffscreen(400, 400);
    // The shell tells a control it asks for the focus, as an iPad's window does, and not that it was clicked.
    shell.finger(1, Pointer::down, 130.0f, 130.0f);
    shell.finger(1, Pointer::up, 130.0f, 130.0f);
    REQUIRE(control.presses == 1);
    CHECK_FALSE(control.cue.visible);

    // Nor when a menu it opened gives the focus back.
    control.processFocusChanged(false, false);
    control.processFocusChanged(true, false);
    CHECK_FALSE(control.cue.visible);
    control.cue.keyboardUsed();
    CHECK(control.cue.visible);
    shell.release();
}

TEST_CASE("A mouse's menu keeps Visage's rows and places", "[kit][touch][menu]") {
    MenuEditor editor(4, 320.0f, 400.0f, false);
    visage::PopupMenu menu;
    visage::PopupMenu sub("A category whose submenu has no room beside it");
    sub.addOption(2, "Silver Tines and every other name as long");
    menu.addSubMenu(std::move(sub));
    editor.context.showMenu(menu, editor.chooser);
    REQUIRE(editor.menu() != nullptr);
    const auto& list = *editor.menu()->lists().front();
    CHECK(MenuEditor::rowHeight(list) == 22.0f);

    // Visage finds the row under a mouse's release in the first list that has it, so none may lie over another.
    editor.menu()->pick(MenuEditor::row(list, 0));
    REQUIRE(editor.menu()->lists().size() == 2);
    CHECK(editor.menu()->lists().back()->right() <= list.x());
}

TEST_CASE("A finger outside a menu closes it and presses nothing", "[kit][touch][menu]") {
    MenuEditor editor(4, 800.0f, 400.0f, true);
    editor.tap({100.0f, 30.0f});
    REQUIRE(editor.menu() != nullptr);
    const visage::Point beside(765.0f, 30.0f);
    editor.tap(beside);
    CHECK(editor.menu() == nullptr);
    CHECK(editor.pressed == 0);
    CHECK(editor.picked == 0);
    editor.tap(beside);
    CHECK(editor.pressed == 1);
}

TEST_CASE("A cancelled finger picks nothing and leaves the menu open", "[kit][touch][menu]") {
    MenuEditor editor(4, 800.0f, 400.0f, true);
    editor.tap({100.0f, 30.0f});
    REQUIRE(editor.menu() != nullptr);
    const auto& list = *editor.menu()->lists().front();
    const auto at = MenuEditor::row(list, 2);
    editor.shell.finger(1, Pointer::down, at.x, at.y);
    editor.shell.finger(1, Pointer::cancel, at.x, at.y);
    CHECK(editor.picked == 0);
    CHECK(list.hoverIndex() == -1);
    CHECK(editor.menu() != nullptr);
}

TEST_CASE("A finger scrolls a menu longer than the window", "[kit][touch][menu]") {
    MenuEditor editor(23, 800.0f, 400.0f, true);
    editor.tap({100.0f, 30.0f});
    REQUIRE(editor.menu() != nullptr);
    auto& list = *editor.menu()->lists().front();
    REQUIRE(hba::ui::Menu::scrolls(list));
    const float x = list.positionInWindow().x + 30.0f;

    // The list follows the finger, which then picks nothing.
    editor.shell.finger(1, Pointer::down, x, 300.0f);
    editor.shell.finger(1, Pointer::drag, x, 200.0f);
    CHECK(list.yPosition() == 100.0f);
    editor.shell.finger(1, Pointer::drag, x, 150.0f);
    CHECK(list.yPosition() == 150.0f);
    editor.shell.finger(1, Pointer::up, x, 150.0f);
    CHECK(editor.picked == 0);
    REQUIRE(editor.menu() != nullptr);

    // It stops at its end, where the last option can be picked.
    for (int i = 0; i < 4; ++i) {
        editor.shell.finger(1, Pointer::down, x, 390.0f);
        editor.shell.finger(1, Pointer::drag, x, 10.0f);
        editor.shell.finger(1, Pointer::up, x, 10.0f);
    }
    CHECK(list.yPosition() == list.renderHeight() - list.height());
    editor.tap(MenuEditor::row(list, 22));
    CHECK(editor.picked == 22);
}

TEST_CASE("One finger at a time plays a menu", "[kit][touch][menu]") {
    MenuEditor editor(23, 800.0f, 400.0f, true);
    editor.tap({100.0f, 30.0f});
    REQUIRE(editor.menu() != nullptr);
    const auto& list = *editor.menu()->lists().front();
    const auto rested = MenuEditor::row(list, 2);
    const float x = rested.x;

    // A second finger neither scrolls the list from under the first nor closes the menu.
    editor.shell.finger(1, Pointer::down, rested.x, rested.y);
    editor.shell.finger(2, Pointer::down, x, 300.0f);
    editor.shell.finger(2, Pointer::drag, x, 100.0f);
    CHECK(list.yPosition() == 0.0f);
    editor.shell.finger(2, Pointer::up, x, 100.0f);
    editor.shell.finger(2, Pointer::down, 765.0f, 30.0f);
    editor.shell.finger(2, Pointer::up, 765.0f, 30.0f);
    REQUIRE(editor.menu() != nullptr);
    CHECK(editor.picked == 0);
    editor.shell.finger(1, Pointer::up, rested.x, rested.y);
    CHECK(editor.picked == 2);
    CHECK(editor.pressed == 0);
}

TEST_CASE("The finger that opened a menu picks nothing as it lifts", "[kit][touch][menu]") {
    MenuEditor editor(4, 800.0f, 400.0f, true);
    int chosen = 0;
    editor.under.setOnRightClick([&] {
        visage::PopupMenu menu;
        for (int option = 1; option <= 3; ++option)
            menu.addOption(option, "Option " + std::to_string(option));
        menu.onSelection() = [&](int option) { chosen = option; };
        editor.context.showMenu(menu, editor.under);
    });
    editor.shell.finger(1, Pointer::down, 100.0f, 80.0f);
    editor.shell.advance(frames(hba::ui::TouchRouter::kHoldSeconds));
    REQUIRE(editor.menu() != nullptr);
    const auto at = MenuEditor::row(*editor.menu()->lists().front(), 2);
    editor.shell.finger(1, Pointer::drag, at.x, at.y);
    editor.shell.finger(1, Pointer::up, at.x, at.y);
    CHECK(chosen == 0);
    CHECK(editor.pressed == 0);
    CHECK(editor.menu() != nullptr);
}

TEST_CASE("A dropdown opens as a finger lifts from it, however long it rested, and not once it slid off",
          "[kit][touch][menu]") {
    MenuEditor editor(4, 800.0f, 400.0f, true);
    editor.shell.finger(1, Pointer::down, 100.0f, 30.0f);
    editor.shell.advance(frames(2.0 * hba::ui::TouchRouter::kHoldSeconds));
    CHECK(editor.menu() == nullptr);
    editor.shell.finger(1, Pointer::drag, 100.0f, 200.0f);
    editor.shell.finger(1, Pointer::up, 100.0f, 200.0f);
    CHECK(editor.menu() == nullptr);

    editor.shell.finger(1, Pointer::down, 100.0f, 30.0f);
    editor.shell.advance(frames(2.0 * hba::ui::TouchRouter::kHoldSeconds));
    editor.shell.finger(1, Pointer::up, 100.0f, 30.0f);
    CHECK(editor.menu() != nullptr);
}

TEST_CASE("A finger that moves on a dropdown scrolls a narrow column and opens nothing", "[kit][touch][menu]") {
    PairModel model;
    Context context{model};
    hba::kit::Shell shell{context, 800.0f, 600.0f};
    ColumnPanel top(context, 50.0f, false), body(context, 900.0f, false);
    hba::kit::SessionChooser chooser{context,          "Filter",
                                     [] { return 4; }, [](int i) { return "Model " + std::to_string(i); },
                                     [] { return 0; }, [](int) {}};
    body.addChild(&chooser);
    shell.place(&top, {0.0f, 0.0f, 800.0f, 50.0f});
    shell.place(&body, {0.0f, 50.0f, 800.0f, 550.0f});
    shell.host().setNarrow(
        {{&top, [&](float w) { return top.narrowHeight(w); }}, {&body, [&](float w) { return body.narrowHeight(w); }}});
    shell.finish();
    shell.setTouch(true);
    shell.openOffscreen(400, 600);
    REQUIRE(context.narrow);
    chooser.setBounds(20.0f, 300.0f, 360.0f, 22.0f);
    const auto menu = [&] { return hba::ui::Menu::over(*shell.rootFrame().topParentFrame()); };
    const float s = context.scale;
    // On the chooser's blank end, `up` pixels above its middle.
    const auto finger = [&](int number, Pointer phase, float up) {
        shell.finger(number, phase, 350.0f / s, (body.y() + 311.0f - up) / s);
    };

    const float start = body.y();
    finger(1, Pointer::down, 0.0f);
    // A second finger on it does nothing, and moves nothing.
    finger(2, Pointer::down, 0.0f);
    finger(2, Pointer::drag, 100.0f);
    CHECK(shell.host().scrolled() == 0.0f);
    finger(2, Pointer::up, 100.0f);
    finger(1, Pointer::drag, 100.0f);
    CHECK(shell.host().scrolled() == 100.0f);
    CHECK(body.y() == start - 100.0f);
    finger(1, Pointer::up, 0.0f);
    CHECK(menu() == nullptr);

    finger(1, Pointer::down, 0.0f);
    finger(1, Pointer::drag, 5.0f); // no further than a tap wanders
    finger(1, Pointer::up, 5.0f);
    CHECK(menu() != nullptr);
    CHECK(shell.host().scrolled() == 100.0f);
    shell.release();
}

TEST_CASE("A menu that loses the keyboard takes no more fingers", "[kit][touch][menu]") {
    MenuEditor editor(4, 800.0f, 400.0f, true);
    editor.tap({100.0f, 30.0f});
    REQUIRE(editor.menu() != nullptr);
    const auto at = MenuEditor::row(*editor.menu()->lists().front(), 2);
    editor.menu()->processFocusChanged(false, false); // as when the window goes behind another
    CHECK(editor.menu() == nullptr);
    editor.tap(at);
    CHECK(editor.picked == 0);
}

TEST_CASE("A finger opens a submenu that stays in a narrow window", "[kit][touch][menu]") {
    MenuEditor editor(4, 320.0f, 600.0f, true);
    int chosen = 0;
    visage::PopupMenu menu;
    menu.addOption(1, "Heading").enable(false);
    visage::PopupMenu sub("Keys");
    sub.addOption(2, "Silver Tines");
    sub.addOption(3, "Quartz Electric");
    menu.addSubMenu(std::move(sub));
    menu.onSelection() = [&](int option) { chosen = option; };
    editor.context.showMenu(menu, editor.chooser);
    REQUIRE(editor.menu() != nullptr);

    editor.tap(MenuEditor::row(*editor.menu()->lists().front(), 0));
    REQUIRE(editor.menu() != nullptr); // a greyed option is not a choice
    CHECK(chosen == 0);

    editor.tap(MenuEditor::row(*editor.menu()->lists().front(), 1));
    REQUIRE(editor.menu() != nullptr);
    REQUIRE(editor.menu()->lists().size() == 2);
    const auto& opened = *editor.menu()->lists().back();
    CHECK(opened.x() >= 0.0f);
    CHECK(opened.right() <= 320.0f);
    editor.tap(MenuEditor::row(opened, 1));
    CHECK(chosen == 3);
    CHECK(editor.menu() == nullptr);
}
