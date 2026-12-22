// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/midi_learn.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using hba::core::MidiLearn;

namespace {

MidiLearn table() {
    return MidiLearn({"cutoff", "res", "", "mode"}, {{1, "plays the mod wheel"}, {64, "holds the sustain pedal"}});
}

struct Move {
    bool moved = false;
    int param = MidiLearn::kNone;
    float value = 0.0f;
};

Move send(MidiLearn& learn, int cc, int value) {
    Move m;
    const auto input = learn.onController(cc, value);
    m.param = input.param;
    m.moved = input.resolve(0.0f, 128, m.value);
    return m;
}

} // namespace

TEST_CASE("MIDI learn agrees with the editor on all 128 controllers", "[midi-learn]") {
    for (int cc = 0; cc < 128; ++cc) {
        CAPTURE(cc);
        auto learn = table();
        const bool reserved =
            cc == 0 || cc == 32 || cc == 6 || cc == 38 || (cc >= 96 && cc <= 101) || cc >= 120 || cc == 1 || cc == 64;
        CHECK(learn.learnable(cc) == !reserved);
        CHECK(learn.whyNot(cc).empty() == !reserved);
        learn.arm(0);
        CHECK_FALSE(send(learn, cc, 64).moved);
        CHECK(learn.paramOf(cc) == (reserved ? MidiLearn::kNone : 0));
        CHECK(send(learn, cc, 90).moved == !reserved);
    }
}

TEST_CASE("An armed parameter learns the next controller, which then moves it", "[midi-learn]") {
    auto learn = table();
    CHECK_FALSE(send(learn, 20, 100).moved);
    learn.arm(0);
    CHECK(learn.armed() == 0);
    // The message that is learned moves nothing: the hardware rests wherever it rests.
    CHECK_FALSE(send(learn, 20, 127).moved);
    CHECK(learn.armed() == MidiLearn::kNone);
    const auto first = send(learn, 20, 127);
    CHECK(first.moved);
    CHECK(first.param == 0);
    CHECK(first.value == Catch::Approx(1.0f));
    CHECK(learn.paramOf(20) == 0);
    CHECK(learn.ccOf(0) == 20);
    const auto report = learn.report();
    CHECK(report.serial == 1);
    CHECK(report.cc == 20);
    CHECK(report.param == 0);
    CHECK(report.previous == MidiLearn::kNone);
    CHECK_FALSE(report.refused);
    // Its 0..127 spread over the normalised range: a toggle flips between 63 and 64.
    CHECK(send(learn, 20, 0).value == 0.0f);
    CHECK(send(learn, 20, 63).value < 0.5f);
    CHECK(send(learn, 20, 64).value > 0.5f);
}

TEST_CASE("A host's sustain-off on stop, arriving while a control waits, is not learned: the control keeps waiting",
          "[midi-learn]") {
    auto learn = MidiLearn({"output"});
    learn.arm(0);
    CHECK_FALSE(send(learn, 64, 0).moved);
    CHECK(learn.armed() == 0);
    CHECK(learn.paramOf(64) == MidiLearn::kNone);
    CHECK(learn.report().serial == 0); // nothing to say: no hand moved
    // The pedal itself, pressed, is learned, and its release then moves the control like any other value.
    CHECK_FALSE(send(learn, 64, 127).moved);
    CHECK(learn.armed() == MidiLearn::kNone);
    CHECK(learn.paramOf(64) == 0);
    const auto release = send(learn, 64, 0);
    CHECK(release.moved);
    CHECK(release.value == 0.0f);
}

TEST_CASE("The channel-mode controllers (120-127) are never learned, at any value", "[midi-learn]") {
    auto learn = MidiLearn({"output"});
    learn.arm(0);
    for (int cc = 120; cc < MidiLearn::kControllers; ++cc)
        for (const int value : {0, 64, 127}) {
            INFO("CC " << cc << " = " << value);
            CHECK_FALSE(learn.learnable(cc));
            CHECK_FALSE(send(learn, cc, value).moved);
            CHECK(learn.armed() == 0);
            CHECK(learn.paramOf(cc) == MidiLearn::kNone);
            CHECK_FALSE(learn.assign(cc, 0));
        }
}

TEST_CASE("A parameter the product refuses is found, with its reason, and never armed, assigned or loaded",
          "[midi-learn]") {
    auto learn = MidiLearn({"cutoff", "voicingPack", "quality"}, {},
                           {{"voicingPack", "each step loads a voicing pack"}, {"quality", ""}, {"gone", "x"}});
    CHECK(learn.indexOf("voicingPack") == 1);
    CHECK(learn.refusal(1) == "each step loads a voicing pack");
    CHECK_FALSE(learn.refusal(2).empty()); // a refusal without words still gives one
    CHECK(learn.refusal(0).empty());
    CHECK(learn.learnableParam(0));
    CHECK_FALSE(learn.learnableParam(1));
    learn.arm(1);
    CHECK(learn.armed() == MidiLearn::kNone);
    CHECK_FALSE(learn.assign(20, 1));
    learn.load("20:voicingPack 21:cutoff");
    CHECK(learn.save() == "21:cutoff");
}

TEST_CASE("One controller moves one parameter: learning a used one takes it, and says from what", "[midi-learn]") {
    auto learn = table();
    REQUIRE(learn.assign(20, 0));
    REQUIRE(learn.assign(21, 1));
    learn.arm(1);
    send(learn, 20, 64);
    CHECK(learn.paramOf(20) == 1);
    CHECK(learn.paramOf(21) == MidiLearn::kNone); // the parameter's own controller is let go
    CHECK(learn.ccOf(0) == MidiLearn::kNone);
    CHECK(learn.report().previous == 0);
    // Arming another disarms the first.
    learn.arm(0);
    learn.arm(3);
    send(learn, 22, 10);
    CHECK(learn.paramOf(22) == 3);
    CHECK(learn.ccOf(0) == MidiLearn::kNone);
}

TEST_CASE("The product's own controllers and the reserved ones are refused, with the reason", "[midi-learn]") {
    auto learn = table();
    learn.arm(0);
    for (const int cc : {0, 1, 6, 32, 38, 64, 96, 99, 101, 120, 121, 123, 127}) {
        CHECK_FALSE(learn.learnable(cc));
        CHECK_FALSE(learn.whyNot(cc).empty());
        CHECK_FALSE(send(learn, cc, 100).moved);
        CHECK(learn.armed() == 0); // still waiting for one it may take
        CHECK(learn.report().refused);
        CHECK(learn.report().cc == cc);
        CHECK_FALSE(learn.assign(cc, 1));
    }
    CHECK(learn.whyNot(1) == "plays the mod wheel");
    CHECK(learn.refusal(2).empty()); // a control the editor never offers has no key, and so no refusal to give
    CHECK(learn.whyNot(121) == "is a channel-mode message");
    for (const int cc : {2, 7, 11, 20, 74, 102, 119})
        CHECK(learn.learnable(cc));

    // A reserved CC whose reason is omitted still refuses on both message and audio threads.
    MidiLearn blankReason({"cutoff"}, {MidiLearn::Reserved{7, ""}});
    CHECK_FALSE(blankReason.learnable(7));
    CHECK_FALSE(blankReason.whyNot(7).empty());
    CHECK_FALSE(blankReason.assign(7, 0));
}

TEST_CASE("A parameter no controller may move is never armed or assigned", "[midi-learn]") {
    auto learn = table();
    CHECK(learn.indexOf("") == MidiLearn::kNone);
    learn.arm(2);
    CHECK(learn.armed() == MidiLearn::kNone);
    learn.arm(7);
    CHECK(learn.armed() == MidiLearn::kNone);
    CHECK_FALSE(learn.assign(20, 2));
    learn.arm(0);
    learn.cancel();
    CHECK_FALSE(send(learn, 20, 1).moved);
    CHECK(learn.paramOf(20) == MidiLearn::kNone);
}

TEST_CASE("Forget lets a parameter's controller go, and every change is counted", "[midi-learn]") {
    auto learn = table();
    const auto before = learn.changes();
    learn.assign(20, 0);
    CHECK(learn.changes() != before);
    const auto assigned = learn.changes();
    learn.forget(1); // holds nothing: no change
    CHECK(learn.changes() == assigned);
    learn.forget(0);
    CHECK(learn.changes() != assigned);
    CHECK(learn.paramOf(20) == MidiLearn::kNone);
    CHECK_FALSE(send(learn, 20, 90).moved);
}

TEST_CASE("The session's text holds the table by key, and loads what it can", "[midi-learn]") {
    auto learn = table();
    learn.assign(74, 3);
    learn.assign(20, 0);
    CHECK(learn.save() == "20:cutoff 74:mode");
    auto other = MidiLearn({"mode", "cutoff"});
    other.load(learn.save());
    CHECK(other.paramOf(20) == 1);
    CHECK(other.paramOf(74) == 0);
    // A key it does not have, a controller it never learns, a malformed pair: skipped; nothing at all: empty.
    other.load("20:gone 1x:cutoff 121:mode :cutoff 33:mode junk 5:cutoff");
    CHECK(other.save() == "5:cutoff 33:mode");
    other.load("");
    CHECK(other.save().empty());
}

TEST_CASE("Pickup waits for the controller to reach the value and follows it until an external move", "[midi-learn]") {
    auto learn = table();
    learn.arm(0);
    CHECK(learn.onController(20, 5).param == MidiLearn::kNone);
    learn.setMode(20, MidiLearn::Mode::pickup);
    float next = 0;
    CHECK_FALSE(learn.onController(20, 42).resolve(0.5f, 128, next));
    CHECK(learn.onController(20, 78).resolve(0.5f, 128, next));
    CHECK(next == Catch::Approx(78.0f / 127.0f));
    CHECK(learn.onController(20, 80).resolve(next, 128, next));
    CHECK(next == Catch::Approx(80.0f / 127.0f));
    CHECK_FALSE(learn.onController(20, 79).resolve(0.1f, 128, next));
    CHECK(learn.onController(20, 8).resolve(0.1f, 128, next));
    CHECK(next == Catch::Approx(8.0f / 127.0f));
    auto restored = table();
    restored.load(learn.save());
    CHECK(restored.modeOf(20) == MidiLearn::Mode::pickup);
    CHECK_FALSE(restored.onController(20, 105).resolve(0.5f, 128, next));
    CHECK(restored.onController(20, 64).resolve(0.5f, 128, next));
}

TEST_CASE("Relative encoders move either way from the current value, one choice per click", "[midi-learn]") {
    using Mode = MidiLearn::Mode;
    struct Messages {
        Mode mode;
        int down, up, neutral;
    };
    for (const auto& [mode, down, up, neutral] :
         {Messages{Mode::twosComplement, 127, 1, 0}, Messages{Mode::binaryOffset, 63, 65, 64},
          Messages{Mode::signedBit, 65, 1, 64}}) {
        auto learn = table();
        REQUIRE(learn.assign(20, 3, mode));
        auto restored = table();
        restored.load(learn.save());
        REQUIRE(restored.modeOf(20) == mode);
        float next = 0;
        CHECK(restored.onController(20, down).resolve(0.5f, 5, next));
        CHECK(next == 0.25f);
        CHECK(restored.onController(20, up).resolve(next, 5, next));
        CHECK(next == 0.5f);
        CHECK_FALSE(restored.onController(20, neutral).resolve(next, 5, next));
        CHECK(restored.onController(20, up).resolve(1.0f, 128, next));
        CHECK(next == 1.0f);
        CHECK(restored.onController(20, down).resolve(0.0f, 128, next));
        CHECK(next == 0.0f);
        restored.arm(0);
        CHECK(restored.onController(20, 0).param == MidiLearn::kNone);
        CHECK(restored.report().previous == 3);
        CHECK(restored.modeOf(20) == Mode::absolute);
        restored.setMode(20, mode);
        restored.forget(0);
        CHECK(restored.paramOf(20) == MidiLearn::kNone);
    }
}
