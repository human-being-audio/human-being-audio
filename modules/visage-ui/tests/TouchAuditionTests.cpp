// SPDX-License-Identifier: GPL-3.0-or-later
// A stage's Touch Play and HOLD (hba::kit::TouchAudition) on a model with one toggle: what sounds, what ends it, the
// chips' grammar and the gestures it leaves in the host's undo.
#include <hba/kit/touch.h>

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <vector>

namespace {

using hba::kit::Kind;
using hba::kit::ParamInfo;
using hba::kit::TouchAudition;
using Chip = TouchAudition::Chip;
using Pressed = TouchAudition::Pressed;

constexpr int kTouchPlay = 0;
constexpr int kHoldParam = 1;

class FakeModel final : public hba::kit::Model {
  public:
    int paramCount() const override { return 2; }
    const ParamInfo& param(int id) const override { return id == kHoldParam ? holdInfo_ : info_; }
    float get(int id) const override { return id == kHoldParam ? holdValue : value; }
    void begin(int) override {
        ++begins;
        ++open;
    }
    void set(int id, float real) override {
        if (open == 0)
            ++unbracketed;
        if (id == kHoldParam)
            holdValue = real;
        else
            value = real;
    }
    void end(int) override {
        ++ends;
        --open;
    }
    std::string format(int, float real) const override { return real >= 0.5f ? "On" : "Off"; }
    std::optional<float> parse(int, std::string_view) const override { return std::nullopt; }
    std::string presetName() const override { return "Init"; }
    std::vector<hba::kit::PresetInfo> presets() const override { return {}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    float value = 0.0f;
    float holdValue = 0.0f;
    int begins = 0, ends = 0, open = 0, unbracketed = 0;

  private:
    ParamInfo info_{.key = "touchPlay", .name = "Touch Play", .kind = Kind::toggle, .max = 1.0f};
    ParamInfo holdInfo_{.key = "padHold", .name = "Drone", .kind = Kind::toggle, .max = 1.0f};
};

struct Played {
    bool on = false;
    int chord = 0;
    bool operator==(const Played&) const = default;
};

// What a stage hears: every start and stop, in order.
struct Rig {
    explicit Rig(TouchAudition::Setup setup = {.touchPlay = kTouchPlay, .chords = 4, .chord = 1}) {
        touch =
            std::make_unique<TouchAudition>(model, setup, [this](bool on, int chord) { heard.push_back({on, chord}); });
    }
    bool soundingNow() const { return !heard.empty() && heard.back().on; }

    FakeModel model;
    std::vector<Played> heard;
    std::unique_ptr<TouchAudition> touch;
};

// The mouse's questions, as visage::MouseEvent answers them.
struct Event {
    bool left = true;
    bool right = false;
    bool shift = false;
    bool cancelled = false;
    bool isLeftButton() const { return left; }
    bool isShiftDown() const { return shift; }
    bool isCancelled() const { return cancelled; }
    bool shouldTriggerPopup() const { return right; }
};

constexpr Event kClick{};
constexpr Event kShiftClick{.shift = true};
constexpr Event kRightClick{.left = false, .right = true};
// The release a host sends when the window loses focus mid-press: no button.
constexpr Event kCancelled{.left = false, .cancelled = true};
constexpr Event kRightUp{.left = false};

} // namespace

TEST_CASE("A press on the stage sounds only while Touch Play is on, until it is released", "[kit][touch]") {
    Rig r;
    r.touch->press();
    CHECK(r.heard.empty());
    r.touch->mouseUp(kClick);
    CHECK(r.heard.empty());

    r.touch->togglePlay();
    REQUIRE(r.touch->enabled());
    r.touch->press();
    CHECK(r.heard == std::vector<Played>{{true, 1}});
    CHECK(r.touch->touching());
    r.touch->drag();
    CHECK(r.heard.size() == 1);
    r.touch->mouseUp(kClick);
    CHECK(r.heard == std::vector<Played>{{true, 1}, {false, 1}});
    CHECK_FALSE(r.touch->sounding());
}

TEST_CASE("PLAY flips Touch Play as one balanced gesture", "[kit][touch]") {
    Rig r;
    CHECK(r.touch->chipPress(Chip::play, kClick) == Pressed::changed);
    CHECK(r.model.value == 1.0f);
    CHECK(r.touch->chipPress(Chip::play, kClick) == Pressed::changed);
    CHECK(r.model.value == 0.0f);
    CHECK(r.model.begins == 2);
    CHECK(r.model.ends == 2);
    CHECK(r.model.open == 0);
    CHECK(r.model.unbracketed == 0);
    CHECK(r.heard.empty());
}

TEST_CASE("A cancelled release ends the press, and another button's does not", "[kit][touch]") {
    Rig r;
    r.touch->togglePlay();
    r.touch->press();
    r.touch->mouseUp(kRightUp);
    CHECK(r.soundingNow());
    r.touch->mouseUp(kCancelled);
    CHECK(r.heard == std::vector<Played>{{true, 1}, {false, 1}});
    CHECK_FALSE(r.touch->touching());
}

TEST_CASE("Turning Touch Play off mid-press ends the press, however it is turned off", "[kit][touch]") {
    SECTION("on the chip") {
        Rig r;
        r.touch->togglePlay();
        r.touch->press();
        r.touch->togglePlay();
        CHECK(r.heard == std::vector<Played>{{true, 1}, {false, 1}});
        r.touch->mouseUp(kClick);
        CHECK(r.heard.size() == 2);
    }
    SECTION("anywhere else, on the next tick") {
        Rig r;
        r.touch->togglePlay();
        r.touch->press();
        r.touch->sync();
        CHECK(r.soundingNow());
        r.model.value = 0.0f;
        r.touch->sync();
        CHECK(r.heard == std::vector<Played>{{true, 1}, {false, 1}});
        r.touch->mouseUp(kClick);
        CHECK(r.heard.size() == 2);
    }
}

TEST_CASE("HOLD latches whatever Touch Play says, outlasts a press and Touch Play, and lets go", "[kit][touch]") {
    Rig r;
    CHECK(r.touch->chipPress(Chip::hold, kClick) == Pressed::changed);
    CHECK(r.heard == std::vector<Played>{{true, 1}});
    CHECK(r.touch->held());

    r.touch->togglePlay();
    r.touch->press();
    r.touch->mouseUp(kClick);
    r.touch->togglePlay();
    r.touch->sync();
    CHECK(r.heard.size() == 1);

    r.touch->chipPress(Chip::hold, kClick);
    CHECK(r.heard == std::vector<Played>{{true, 1}, {false, 1}});
    CHECK_FALSE(r.touch->sounding());
}

TEST_CASE("HOLD turned on mid-press keeps the press sounding past its release, started once", "[kit][touch]") {
    Rig r;
    r.touch->togglePlay();
    r.touch->press();
    r.touch->toggleHold();
    r.touch->mouseUp(kClick);
    CHECK(r.heard == std::vector<Played>{{true, 1}});
    CHECK(r.touch->held());
    r.touch->toggleHold();
    CHECK(r.heard == std::vector<Played>{{true, 1}, {false, 1}});
}

TEST_CASE("A press while HOLD sounds moves the held audition only where it follows the press", "[kit][touch]") {
    SECTION("a note: the press adds nothing") {
        Rig r;
        r.touch->togglePlay();
        r.touch->toggleHold();
        r.touch->press();
        r.touch->drag();
        r.touch->mouseUp(kClick);
        CHECK(r.heard.size() == 1);
    }
    SECTION("a place: the press and its drag move it, and it sounds on after") {
        Rig r({.touchPlay = kTouchPlay, .chords = 4, .follows = true});
        r.touch->toggleHold();
        r.touch->press();
        r.touch->drag();
        r.touch->mouseUp(kClick);
        CHECK(r.heard == std::vector<Played>{{true, 0}, {true, 0}, {true, 0}});
        CHECK(r.touch->held());
        r.touch->togglePlay();
        r.touch->press();
        r.touch->drag();
        r.touch->mouseUp(kClick);
        CHECK(r.heard.size() == 5);
        CHECK(r.soundingNow());
    }
}

TEST_CASE("The wheel steps whole chords from a trackpad's fractions, and a held chord follows", "[kit][touch]") {
    Rig r;
    for (int i = 0; i < 3; ++i)
        CHECK_FALSE(r.touch->wheel(0.25f));
    CHECK(r.touch->chord() == 1);
    CHECK(r.touch->wheel(0.25f));
    CHECK(r.touch->chord() == 2);
    CHECK(r.heard.empty());

    r.touch->toggleHold();
    CHECK(r.touch->wheel(-3.5f));
    CHECK(r.touch->chord() == 3);
    CHECK(r.heard.back() == Played{true, 3});
    CHECK_FALSE(r.touch->wheel(0.25f));
    CHECK(r.touch->wheel(1.5f));
    CHECK(r.touch->chord() == 0);
    CHECK(r.heard.back() == Played{true, 0});
    CHECK(r.heard.size() == 3);
}

TEST_CASE("The chips' grammar: right-click PLAY for its menu, Shift-click either for the chord", "[kit][touch]") {
    Rig r;
    CHECK(r.touch->chipPress(Chip::play, kRightClick) == Pressed::menu);
    CHECK(r.touch->chipPress(Chip::hold, kRightClick) == Pressed::nothing);
    CHECK(r.model.begins == 0);
    CHECK_FALSE(r.touch->held());

    CHECK(r.touch->chipPress(Chip::play, kShiftClick) == Pressed::changed);
    CHECK(r.touch->chipPress(Chip::hold, kShiftClick) == Pressed::changed);
    CHECK(r.touch->chord() == 3);
    CHECK_FALSE(r.touch->enabled());
    CHECK_FALSE(r.touch->held());
    CHECK(r.touch->chipPress(Chip::play, kShiftClick) == Pressed::changed);
    CHECK(r.touch->chord() == 0);
}

TEST_CASE("A play key sounds whatever Touch Play says, until it is let go", "[kit][touch]") {
    Rig r;
    r.touch->audition();
    r.touch->sync();
    CHECK(r.heard == std::vector<Played>{{true, 1}});
    r.touch->release();
    CHECK(r.heard == std::vector<Played>{{true, 1}, {false, 1}});
}

TEST_CASE("Closing the editor stops what sounds, and only that", "[kit][touch]") {
    SECTION("HOLD") {
        Rig r;
        r.touch->toggleHold();
        r.touch.reset();
        CHECK(r.heard == std::vector<Played>{{true, 1}, {false, 1}});
    }
    SECTION("a press") {
        Rig r;
        r.touch->togglePlay();
        r.touch->press();
        r.touch.reset();
        CHECK(r.heard == std::vector<Played>{{true, 1}, {false, 1}});
    }
    SECTION("nothing") {
        Rig r;
        r.touch.reset();
        CHECK(r.heard.empty());
    }
}

TEST_CASE("A host-backed holdParam stays in sync with the model, offers a menu, and survives close", "[kit][touch]") {
    Rig r({.touchPlay = kTouchPlay, .chords = 1, .chord = 0, .follows = false, .holdParam = kHoldParam});
    CHECK_FALSE(r.touch->held());
    CHECK(r.touch->chipPress(Chip::hold, kRightClick) == Pressed::menu);
    CHECK(r.touch->chipPress(Chip::hold, kClick) == Pressed::changed);
    CHECK(r.model.holdValue == 1.0f);
    CHECK(r.touch->held());
    CHECK(r.model.begins == 1);
    CHECK(r.model.ends == 1);
    CHECK(r.model.open == 0);
    CHECK(r.model.unbracketed == 0);

    // An external parameter write stays reflected immediately.
    r.model.holdValue = 0.0f;
    CHECK_FALSE(r.touch->held());

    // Pressing audition while hold is off, then turning hold on via automation still releases the temporary audition.
    r.touch->audition();
    CHECK(r.heard == std::vector<Played>{{true, 0}});
    r.model.holdValue = 1.0f;
    r.touch->release();
    CHECK(r.heard == std::vector<Played>{{true, 0}, {false, 0}});
    CHECK_FALSE(r.touch->touching());

    // Pressing audition while hold is off, then flipping hold via toggleHold also stops the temporary audition.
    r.model.holdValue = 0.0f;
    r.touch->audition();
    CHECK(r.heard.size() == 3);
    r.touch->toggleHold();
    CHECK(r.heard.size() == 4);
    CHECK(r.heard.back() == Played{false, 0});
    CHECK(r.model.holdValue == 1.0f);

    // Closing the editor leaves the saved host holdParam intact.
    r.touch.reset();
    CHECK(r.model.holdValue == 1.0f);
    CHECK(r.heard.size() == 4);
}
