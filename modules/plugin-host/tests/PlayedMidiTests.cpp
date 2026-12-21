// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/played_midi.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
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

TEST_CASE("One thread plays while another drains, and nothing is lost or reordered", "[played]") {
    hba::host::PlayedMidi played;
    constexpr int kMessages = 200000;
    std::atomic<bool> done{false};
    std::thread player([&] {
        for (int i = 0; i < kMessages;) {
            if (played.push(0x90, static_cast<std::uint8_t>(i & 0x7f), static_cast<std::uint8_t>((i >> 7) & 0x7f)))
                ++i;
            else
                std::this_thread::yield();
        }
        done.store(true);
    });

    int next = 0;
    bool ordered = true;
    const auto take = [&] {
        (void)played.drain([&](std::uint8_t, std::uint8_t low, std::uint8_t high) {
            ordered = ordered && (low | (high << 7)) == (next & 0x3fff);
            ++next;
        });
    };
    while (!done.load())
        take();
    player.join();
    take();
    CHECK(next == kMessages);
    CHECK(ordered);
}
