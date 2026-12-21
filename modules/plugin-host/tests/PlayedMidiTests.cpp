// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/played_midi.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>

namespace {
struct Message {
    std::uint8_t status, data1, data2;
    bool operator==(const Message&) const = default;
};

std::vector<Message> drained(hba::host::PlayedMidi& played, bool& whole) {
    std::vector<Message> out;
    whole = played.drain([&](std::uint8_t s, std::uint8_t a, std::uint8_t b) { out.push_back({s, a, b}); });
    return out;
}
} // namespace

TEST_CASE("Played MIDI reaches the audio thread in the order it was played", "[played]") {
    hba::host::PlayedMidi played;
    bool whole = false;
    CHECK(drained(played, whole).empty());
    CHECK(whole);

    REQUIRE(played.push(0xe1, 0x7f, 0x3f));
    REQUIRE(played.push(0xb1, 74, 127));
    REQUIRE(played.push(0x91, 60, 100));
    CHECK(drained(played, whole) == std::vector<Message>{{0xe1, 0x7f, 0x3f}, {0xb1, 74, 127}, {0x91, 60, 100}});
    CHECK(whole);
    CHECK(drained(played, whole).empty());
}

TEST_CASE("A full queue loses the message and the next drain says so, once", "[played]") {
    hba::host::PlayedMidi played;
    for (std::size_t i = 0; i < hba::host::PlayedMidi::kCapacity; ++i)
        REQUIRE(played.push(0x91, static_cast<std::uint8_t>(i & 0x7f), 1));
    CHECK_FALSE(played.push(0x81, 60, 0));

    bool whole = true;
    CHECK(drained(played, whole).size() == hba::host::PlayedMidi::kCapacity);
    CHECK_FALSE(whole);
    REQUIRE(played.push(0x91, 61, 1));
    CHECK(drained(played, whole).size() == 1);
    CHECK(whole);
}

// The player's thread runs between any two steps of a drain. Here it runs inside the handler, which is one such place
// and the same every run: a note goes down behind the messages this drain took, and its note-off is the one lost.
TEST_CASE("A loss empties the queue, so no note waits there for the note-off that was lost", "[played]") {
    hba::host::PlayedMidi played;
    REQUIRE(played.push(0xb1, 74, 0));

    int handled = 0;
    const bool whole = played.drain([&](std::uint8_t, std::uint8_t, std::uint8_t) {
        ++handled;
        REQUIRE(played.push(0x91, 60, 100));
        for (std::size_t i = 2; i < hba::host::PlayedMidi::kCapacity; ++i)
            REQUIRE(played.push(0xb1, 74, static_cast<std::uint8_t>(i & 0x7f)));
        REQUIRE_FALSE(played.push(0x81, 60, 0));
    });
    CHECK(handled == 1);
    CHECK_FALSE(whole);

    bool after = false;
    CHECK(drained(played, after).empty());
    CHECK(after);

    REQUIRE(played.push(0x91, 62, 100));
    REQUIRE(played.push(0x81, 62, 0));
    CHECK(drained(played, after) == std::vector<Message>{{0x91, 62, 100}, {0x81, 62, 0}});
    CHECK(after);
}

// What the processor does with a drain, kept as the notes that are down: a loss silences them all.
TEST_CASE("However the queue overflows between two threads, no note is left down", "[played]") {
    hba::host::PlayedMidi played;
    constexpr int kNotes = 200000;
    std::atomic<bool> done{false};
    std::thread player([&] {
        for (int i = 0; i < kNotes; ++i) {
            const auto note = static_cast<std::uint8_t>(i & 0x7f);
            (void)played.push(0x91, note, 100);
            (void)played.push(0x81, note, 0);
        }
        done.store(true);
    });

    std::array<int, 128> down{};
    int losses = 0;
    const auto take = [&] {
        const bool whole = played.drain([&](std::uint8_t status, std::uint8_t note, std::uint8_t) {
            if (status == 0x91)
                ++down[note];
            else if (down[note] > 0)
                --down[note];
        });
        if (!whole) {
            down.fill(0);
            ++losses;
        }
    };
    while (!done.load()) {
        take();
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
    player.join();
    take();
    take();
    CHECK(losses > 0);
    CHECK(down == std::array<int, 128>{});
}

TEST_CASE("One thread plays while another drains a queue that never fills, and nothing is lost or reordered",
          "[played]") {
    hba::host::PlayedMidi played;
    constexpr int kMessages = 200000;
    // The player waits for the drain rather than fill the queue: a full queue loses messages by design.
    std::atomic<int> taken{0};
    std::atomic<bool> done{false};
    std::atomic<bool> refused{false};
    std::thread player([&] {
        for (int i = 0; i < kMessages;) {
            if (i - taken.load() >= static_cast<int>(hba::host::PlayedMidi::kCapacity / 2)) {
                std::this_thread::yield();
                continue;
            }
            if (!played.push(0x90, static_cast<std::uint8_t>(i & 0x7f), static_cast<std::uint8_t>((i >> 7) & 0x7f)))
                refused.store(true);
            ++i;
        }
        done.store(true);
    });

    int next = 0;
    bool ordered = true;
    bool whole = true;
    const auto take = [&] {
        whole = played.drain([&](std::uint8_t, std::uint8_t low, std::uint8_t high) {
            ordered = ordered && (low | (high << 7)) == (next & 0x3fff);
            ++next;
        }) && whole;
        taken.store(next);
    };
    while (!done.load())
        take();
    player.join();
    take();
    CHECK(next == kMessages);
    CHECK(ordered);
    CHECK(whole);
    CHECK_FALSE(refused.load());
}
