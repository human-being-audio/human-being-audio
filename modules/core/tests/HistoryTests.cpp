// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/history.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

namespace {
using IntHistory = hba::core::History<int>;

enum class TestParam : std::uint16_t { cutoff = 3, drive = 4 };
} // namespace

TEST_CASE("History supports undo/redo and coalescing within the window", "[history]") {
    IntHistory h;
    CHECK_FALSE(h.canUndo());
    CHECK_FALSE(h.canRedo());
    CHECK_FALSE(h.isSlotB());

    h.push(1);
    h.pushCoalesced(2, 42u, 1000);
    h.pushCoalesced(3, 42u, 1200); // same tag within 450 ms -> still one undo entry
    h.pushCoalesced(4, 42u, 1600); // window restarts at every coalesced call
    CHECK(h.canUndo());

    const auto u1 = h.undo(5);
    REQUIRE(u1.has_value());
    CHECK(*u1 == 2);
    const auto u2 = h.undo(2);
    REQUIRE(u2.has_value());
    CHECK(*u2 == 1);
    CHECK_FALSE(h.canUndo());

    const auto r1 = h.redo(1);
    REQUIRE(r1.has_value());
    CHECK(*r1 == 2);
    const auto r2 = h.redo(2);
    REQUIRE(r2.has_value());
    CHECK(*r2 == 5);
    CHECK_FALSE(h.canRedo());
}

TEST_CASE("History coalescing splits on time, tag, push, undo and backwards clocks", "[history]") {
    SECTION("A burst separated by more than the window is two steps") {
        IntHistory h;
        h.pushCoalesced(1, 7u, 1000);
        h.pushCoalesced(2, 7u, 1000 + hba::core::kCoalesceWindowMs + 1);
        REQUIRE(h.undo(3) == 2);
        REQUIRE(h.undo(2) == 1);
        CHECK_FALSE(h.canUndo());
    }
    SECTION("A different tag is a new step") {
        IntHistory h;
        h.pushCoalesced(1, 7u, 1000);
        h.pushCoalesced(2, 8u, 1010);
        REQUIRE(h.undo(3) == 2);
        REQUIRE(h.undo(2) == 1);
    }
    SECTION("Tag zero never coalesces") {
        IntHistory h;
        h.pushCoalesced(1, 0u, 1000);
        h.pushCoalesced(2, 0u, 1001);
        REQUIRE(h.undo(3) == 2);
        REQUIRE(h.undo(2) == 1);
    }
    SECTION("push() ends a run") {
        IntHistory h;
        h.pushCoalesced(1, 7u, 1000);
        h.push(2);
        h.pushCoalesced(3, 7u, 1010);
        REQUIRE(h.undo(4) == 3);
        REQUIRE(h.undo(3) == 2);
        REQUIRE(h.undo(2) == 1);
    }
    SECTION("A clock that runs backwards never coalesces") {
        IntHistory h;
        h.pushCoalesced(1, 7u, 1000);
        h.pushCoalesced(2, 7u, 500);
        REQUIRE(h.undo(3) == 2);
        CHECK(h.canRedo());
        h.push(1); // duplicate of the top entry still clears stale redo
        CHECK_FALSE(h.canRedo());
    }
}

TEST_CASE("Parameter tags coalesce a wheel burst but keep separate drags apart", "[history]") {
    using hba::core::parameterTag;
    STATIC_REQUIRE(parameterTag(TestParam::cutoff) != parameterTag(TestParam::drive));
    STATIC_REQUIRE(parameterTag(TestParam::cutoff) == parameterTag(3));
    // Disjoint from the hand-picked curve/lane/divider tags products use.
    for (const std::uint64_t productTag : {0x1000u + 3u, 0x2000u, 100u + 3u, 200u, 203u, 301u, 313u})
        CHECK(parameterTag(TestParam::cutoff) != productTag);
    CHECK(parameterTag(TestParam::cutoff) > 0xffff'ffffu);

    // Model contract: nudges use pushCoalesced(parameterTag), drag/click begins use push().
    IntHistory h;
    int value = 0;
    const auto nudge = [&](std::int64_t nowMs) {
        h.pushCoalesced(value, parameterTag(TestParam::cutoff), nowMs);
        ++value;
    };
    const auto drag = [&](int steps) {
        h.push(value);
        value += steps;
    };

    for (int notch = 0; notch < 10; ++notch)
        nudge(1000 + 60 * notch); // ten wheel notches 60 ms apart
    CHECK(value == 10);
    drag(5); // a drag right after the burst is its own step
    drag(5); // ... and so is a second drag of the same knob straight after
    nudge(2000);
    nudge(2050);

    REQUIRE(h.undo(value) == 20); // the final two-notch burst
    REQUIRE(h.undo(20) == 15);    // second drag
    REQUIRE(h.undo(15) == 10);    // first drag
    REQUIRE(h.undo(10) == 0);     // the whole ten-notch burst
    CHECK_FALSE(h.canUndo());
}

TEST_CASE("History caps both stacks at kMaxDepth, dropping the oldest entries", "[history]") {
    hba::core::History<int, 4> h;
    for (int i = 0; i < 10; ++i)
        h.push(i);
    int current = 10;
    int undone = 0;
    while (auto previous = h.undo(current)) {
        current = *previous;
        ++undone;
    }
    CHECK(undone == 4);
    CHECK(current == 6); // 0..5 fell off the front

    int redone = 0;
    while (auto next = h.redo(current)) {
        current = *next;
        ++redone;
    }
    CHECK(redone == 4);
    CHECK(current == 10);
}

TEST_CASE("Each A/B slot keeps its own undo history", "[history]") {
    IntHistory h;
    // Slot A: 0 -> 1 -> 2.
    h.push(0);
    h.push(1);
    int current = 2;

    // First switch into B starts from A's sound with an empty history.
    current = h.toggleAB(current);
    CHECK(h.isSlotB());
    CHECK(current == 2);
    CHECK_FALSE(h.canUndo());
    CHECK_FALSE(h.canRedo());

    // Slot B: 2 -> 20 -> 21.
    h.push(current);
    current = 20;
    h.push(current);
    current = 21;

    // Back to A: Undo walks A's edits only.
    current = h.toggleAB(current);
    CHECK_FALSE(h.isSlotB());
    CHECK(current == 2);
    REQUIRE(h.undo(current) == 1);
    current = 1;
    CHECK(h.canRedo());

    // A's pending redo stays with A; B's history comes back intact.
    current = h.toggleAB(current);
    CHECK(current == 21);
    CHECK_FALSE(h.canRedo());
    REQUIRE(h.undo(current) == 20);
    REQUIRE(h.undo(20) == 2);
    CHECK_FALSE(h.canUndo());
    current = 2;

    current = h.toggleAB(current);
    CHECK(current == 1);
    REQUIRE(h.redo(current) == 2);
    REQUIRE(h.undo(2) == 1);
    REQUIRE(h.undo(1) == 0);
    CHECK_FALSE(h.canUndo());
}

TEST_CASE("An edit resumed after Undo is a step only if it moves on, and keeps the redo until then", "[history]") {
    IntHistory h;
    h.push(1);
    REQUIRE(h.undo(2) == 1);
    h.resume(1);
    SECTION("nothing moved") {
        h.closeResumed(1);
        CHECK_FALSE(h.canUndo());
        CHECK(h.redo(1) == 2);
    }
    SECTION("moved on") {
        h.closeResumed(5);
        CHECK_FALSE(h.canRedo());
        CHECK(h.undo(5) == 1);
    }
    SECTION("another session began meanwhile") {
        h = {};
        h.closeResumed(5);
        CHECK_FALSE(h.canUndo());
    }
    CHECK_FALSE(h.resumed());
}

TEST_CASE("Toggling A/B breaks a coalescing run", "[history]") {
    IntHistory h;
    h.pushCoalesced(0, 9u, 1000);
    int current = h.toggleAB(1);
    current = h.toggleAB(current);
    h.pushCoalesced(current, 9u, 1010); // same tag inside the window, but after a toggle
    REQUIRE(h.undo(2) == 1);
    REQUIRE(h.undo(1) == 0);
}

TEST_CASE("copyActiveToOther is undoable in the other slot only", "[history]") {
    IntHistory h;
    int current = h.toggleAB(5); // A = 5, enter B (= 5)
    h.push(current);
    current = 50; // B edited to 50
    current = h.toggleAB(current);
    CHECK(current == 5);
    h.push(current);
    current = 6; // A edited to 6

    h.copyActiveToOther(current); // B := 6
    CHECK_FALSE(h.isSlotB());
    REQUIRE(h.undo(current) == 5); // A's own edit, not the copy
    current = 5;
    REQUIRE(h.redo(current) == 6);
    current = 6;

    current = h.toggleAB(current);
    CHECK(h.isSlotB());
    CHECK(current == 6);
    REQUIRE(h.undo(current) == 50); // undoes the copy
    REQUIRE(h.undo(50) == 5);       // then B's own edit
    CHECK_FALSE(h.canUndo());

    // Copying an identical snapshot records nothing; copying into an unvisited slot just initialises it.
    IntHistory fresh;
    fresh.copyActiveToOther(7);
    CHECK(fresh.toggleAB(7) == 7);
    CHECK_FALSE(fresh.canUndo());
    fresh.copyActiveToOther(7);
    CHECK(fresh.toggleAB(7) == 7);
    CHECK_FALSE(fresh.canUndo());
}

TEST_CASE("clearHistory drops both slots' stacks but keeps the A/B snapshots", "[history]") {
    IntHistory h;
    h.push(0);
    int current = h.toggleAB(1);
    h.push(current);
    current = 2;
    h.clearHistory();
    CHECK_FALSE(h.canUndo());
    current = h.toggleAB(current);
    CHECK(current == 1);
    CHECK_FALSE(h.canUndo());
    CHECK(h.toggleAB(current) == 2);
}

TEST_CASE("dropIfUnchanged pops a no-op push and keeps a genuine change", "[history]") {
    IntHistory h;
    h.push(10);
    CHECK(h.dropIfUnchanged(10));
    CHECK_FALSE(h.canUndo());

    h.push(10);
    CHECK_FALSE(h.dropIfUnchanged(20));
    CHECK(h.canUndo());
    REQUIRE(h.undo(20) == 10);
}

TEST_CASE("A nudge burst that comes back where it began, then goes on, is still one step", "[history]") {
    // The model's contract for a burst of nudges on one control: each nudge opens with pushCoalesced and closes with
    // dropIfUnchanged.
    IntHistory h;
    int value = 5;
    std::int64_t nowMs = 1000;
    const auto nudge = [&](int by) {
        h.pushCoalesced(value, 7u, nowMs);
        value += by;
        h.dropIfUnchanged(value);
        nowMs += 40;
    };
    nudge(+1);
    nudge(-1); // back at 5: the burst's step goes
    CHECK_FALSE(h.canUndo());
    nudge(+1); // still inside the window, so a burst that has no step would leave this one without one
    REQUIRE(h.canUndo());
    CHECK(h.undo(value) == 5);
}

TEST_CASE("A step dropped unchanged gives back the redo and the oldest step its push took", "[history]") {
    SECTION("Redo survives a press that moves nothing") {
        IntHistory h;
        h.push(1);
        REQUIRE(h.undo(2) == 1);
        h.push(1);
        CHECK_FALSE(h.canRedo());
        CHECK(h.dropIfUnchanged(1));
        CHECK_FALSE(h.canUndo());
        REQUIRE(h.canRedo());
        CHECK(h.redo(1) == 2);
    }
    SECTION("A full history keeps its oldest step") {
        hba::core::History<int, 3> h;
        h.push(0);
        h.push(1);
        h.push(2);
        h.push(3);
        CHECK(h.dropIfUnchanged(3));
        CHECK(h.undo(3) == 2);
        CHECK(h.undo(2) == 1);
        CHECK(h.undo(1) == 0);
        CHECK_FALSE(h.canUndo());
    }
    SECTION("A push that found its step already on top takes no step away") {
        IntHistory h;
        h.push(4);
        h.push(5);
        REQUIRE(h.undo(6) == 5); // now at 5, with 4 to undo and 6 to redo
        h.push(4);               // the sound went back to 4 unrecorded, so this press records nothing
        CHECK_FALSE(h.dropIfUnchanged(4));
        REQUIRE(h.canUndo());
        CHECK(h.undo(4) == 4);
        CHECK(h.redo(4) == 4);
        CHECK(h.redo(4) == 6);
    }
    SECTION("A burst of nudges that comes back gives back the redo it took") {
        IntHistory h;
        h.push(1);
        REQUIRE(h.undo(2) == 1);
        h.pushCoalesced(1, 7u, 1000);
        CHECK_FALSE(h.dropIfUnchanged(2));
        h.pushCoalesced(2, 7u, 1040);
        CHECK(h.dropIfUnchanged(1));
        CHECK_FALSE(h.canUndo());
        REQUIRE(h.canRedo());
        CHECK(h.redo(1) == 2);
    }
    SECTION("Undo between the push and the drop keeps what it made") {
        IntHistory h;
        h.push(1);
        REQUIRE(h.undo(2) == 1);
        h.push(1);
        REQUIRE(h.undo(1) == 1);
        CHECK_FALSE(h.dropIfUnchanged(1));
        CHECK(h.redo(1) == 1);
        CHECK_FALSE(h.canRedo());
    }
}
