// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/control.h>
#include <hba/host/dry_delay.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <vector>

namespace {

struct Block {
    std::vector<float> left, right;
    std::array<float*, 2> pointers{};

    Block(int numSamples, float start)
        : left(static_cast<std::size_t>(numSamples)), right(static_cast<std::size_t>(numSamples)) {
        for (int i = 0; i < numSamples; ++i) {
            left[static_cast<std::size_t>(i)] = start + static_cast<float>(i);
            right[static_cast<std::size_t>(i)] = -(start + static_cast<float>(i));
        }
        pointers = {left.data(), right.data()};
    }
};

// At 1 kHz the 4 ms return from a bypass fades over 4 samples.
constexpr double kRate = 1000.0;

} // namespace

TEST_CASE("A bypassed block plays the input from the latency before", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(3, kRate);
    Block first(4, 1.0f);
    delay.playBypassed(first.pointers.data(), 2, 4);
    CHECK(first.left == std::vector<float>{0.0f, 0.0f, 0.0f, 1.0f});
    CHECK(first.right == std::vector<float>{0.0f, 0.0f, 0.0f, -1.0f});
    Block second(2, 5.0f);
    delay.playBypassed(second.pointers.data(), 2, 2);
    CHECK(second.left == std::vector<float>{2.0f, 3.0f});
}

TEST_CASE("A block the effect plays is fed and left as it is", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(2, kRate);
    Block played(3, 1.0f);
    CHECK_FALSE(delay.advance(played.pointers.data(), 2, 3));
    CHECK(played.left == std::vector<float>{1.0f, 2.0f, 3.0f});
    Block bypassed(2, 10.0f);
    delay.playBypassed(bypassed.pointers.data(), 2, 2);
    CHECK(bypassed.left == std::vector<float>{2.0f, 3.0f});
    CHECK(bypassed.right == std::vector<float>{-2.0f, -3.0f});
}

TEST_CASE("No latency, or no prepare, passes the input through", "[dry-delay]") {
    hba::host::StereoDryDelay unprepared;
    Block block(3, 1.0f);
    unprepared.playBypassed(block.pointers.data(), 2, 3);
    CHECK(block.left == std::vector<float>{1.0f, 2.0f, 3.0f});

    hba::host::StereoDryDelay none;
    none.prepare(0, kRate);
    none.playBypassed(block.pointers.data(), 2, 3);
    CHECK(block.left == std::vector<float>{1.0f, 2.0f, 3.0f});
}

TEST_CASE("A shorter delay reads the same history, never past the longest", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(4, kRate);
    Block fill(6, 1.0f);
    CHECK_FALSE(delay.advance(fill.pointers.data(), 2, 6));
    delay.setDelay(1);
    CHECK(delay.delay() == 1);
    Block shorter(1, 7.0f);
    delay.playBypassed(shorter.pointers.data(), 2, 1);
    CHECK(shorter.left[0] == 6.0f);
    delay.setDelay(99);
    CHECK(delay.delay() == 4);
    Block longest(1, 8.0f);
    delay.playBypassed(longest.pointers.data(), 2, 1);
    CHECK(longest.left[0] == 4.0f);
}

TEST_CASE("Only prepare silences the lines, so a host's reset leaves the bypass its input", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(2, kRate);
    Block fill(4, 1.0f);
    CHECK_FALSE(delay.advance(fill.pointers.data(), 2, 4));
    Block kept(2, 9.0f);
    delay.playBypassed(kept.pointers.data(), 2, 2);
    CHECK(kept.left == std::vector<float>{3.0f, 4.0f});

    delay.prepare(2, kRate);
    Block after(2, 9.0f);
    delay.playBypassed(after.pointers.data(), 2, 2);
    CHECK(after.left == std::vector<float>{0.0f, 0.0f});
    CHECK(after.right == std::vector<float>{0.0f, 0.0f});
}

TEST_CASE("A mono block feeds the left line alone", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(1, kRate);
    Block mono(3, 1.0f);
    delay.playBypassed(mono.pointers.data(), 1, 3);
    CHECK(mono.left == std::vector<float>{0.0f, 1.0f, 2.0f});
    CHECK(mono.right == std::vector<float>{-1.0f, -2.0f, -3.0f});
}

TEST_CASE("Each side plays what a DelayLine of the latency plays", "[dry-delay]") {
    constexpr int latency = 37;
    hba::host::StereoDryDelay delay;
    delay.prepare(latency, kRate);
    std::array<hba::dsp::DelayLine<float>, 2> reference;
    for (auto& line : reference)
        line.prepare(latency);
    float next = 0.25f;
    for (const int numSamples : {1, 64, 13, 37, 38, 200, 5}) {
        for (const bool bypassed : {false, true}) {
            Block block(numSamples, next);
            Block expected = block;
            expected.pointers = {expected.left.data(), expected.right.data()};
            next += static_cast<float>(numSamples);
            for (std::size_t ch = 0; ch < 2; ++ch)
                for (int i = 0; i < numSamples; ++i) {
                    float& sample = expected.pointers[ch][i];
                    const float dry = reference[ch].process(sample);
                    if (bypassed)
                        sample = dry;
                }
            if (bypassed)
                delay.playBypassed(block.pointers.data(), 2, numSamples);
            else
                (void)delay.advance(block.pointers.data(), 2, numSamples);
            CHECK(block.left == expected.left);
            CHECK(block.right == expected.right);
        }
    }
}

namespace {

// What an emptied engine plays: nothing yet.
void playEmptied(Block& block) {
    std::fill(block.left.begin(), block.left.end(), 100.0f);
    std::fill(block.right.begin(), block.right.end(), -100.0f);
}

} // namespace

TEST_CASE("The first block after a bypass says so, and only that one", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(3, kRate);
    Block block(4, 1.0f);
    CHECK_FALSE(delay.advance(block.pointers.data(), 2, 4));
    delay.playBypassed(block.pointers.data(), 2, 4);
    delay.playBypassed(block.pointers.data(), 2, 4);
    CHECK(delay.advance(block.pointers.data(), 2, 4));
    CHECK_FALSE(delay.advance(block.pointers.data(), 2, 4));
    CHECK_FALSE(delay.advance(block.pointers.data(), 2, 4));
}

TEST_CASE("Back from a bypass, the delayed input plays until the latency has passed, then fades to the effect",
          "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(3, kRate);
    Block before(4, 1.0f);
    delay.playBypassed(before.pointers.data(), 2, 4);

    Block back(10, 5.0f);
    REQUIRE(delay.advance(back.pointers.data(), 2, 10));
    playEmptied(back);
    delay.blend(0, 10, back.left.data(), back.right.data());
    // The input from 3 samples before (2, 3, 4, 5, ...) through the engine's first sample, then 3/4, 2/4, 1/4 of it.
    CHECK(back.left == std::vector<float>{2.0f, 3.0f, 4.0f, 5.0f, 29.5f, 53.5f, 77.0f, 100.0f, 100.0f, 100.0f});
    CHECK(back.right ==
          std::vector<float>{-2.0f, -3.0f, -4.0f, -5.0f, -29.5f, -53.5f, -77.0f, -100.0f, -100.0f, -100.0f});

    Block later(3, 15.0f);
    CHECK_FALSE(delay.advance(later.pointers.data(), 2, 3));
    playEmptied(later);
    delay.blend(0, 3, later.left.data(), later.right.data());
    CHECK(later.left == std::vector<float>{100.0f, 100.0f, 100.0f});
}

TEST_CASE("A return spread over blocks and slices plays as one", "[dry-delay]") {
    const auto play = [](const std::vector<int>& blocks, int slice) {
        hba::host::StereoDryDelay delay;
        delay.prepare(5, kRate);
        Block before(8, 1.0f);
        delay.playBypassed(before.pointers.data(), 2, 8);
        std::vector<float> out;
        float next = 9.0f;
        for (const int numSamples : blocks) {
            Block block(numSamples, next);
            next += static_cast<float>(numSamples);
            (void)delay.advance(block.pointers.data(), 2, numSamples);
            playEmptied(block);
            for (int offset = 0; offset < numSamples; offset += slice) {
                const int count = std::min(slice, numSamples - offset);
                delay.blend(offset, count, block.left.data() + offset, block.right.data() + offset);
            }
            out.insert(out.end(), block.left.begin(), block.left.end());
        }
        return out;
    };
    const auto whole = play({16}, 16);
    CHECK(play({3, 1, 7, 5}, 16) == whole);
    CHECK(play({16}, 3) == whole);
    CHECK(play({2, 9, 5}, 2) == whole);
}

TEST_CASE("Bypassed again partway back, the return starts over", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(2, kRate);
    Block block(2, 1.0f);
    delay.playBypassed(block.pointers.data(), 2, 2);
    Block part(2, 3.0f);
    REQUIRE(delay.advance(part.pointers.data(), 2, 2));
    Block again(2, 5.0f);
    delay.playBypassed(again.pointers.data(), 2, 2);
    Block back(6, 7.0f);
    REQUIRE(delay.advance(back.pointers.data(), 2, 6));
    playEmptied(back);
    delay.blend(0, 6, back.left.data(), back.right.data());
    CHECK(back.left == std::vector<float>{5.0f, 6.0f, 7.0f, 31.0f, 54.5f, 77.5f});
}

TEST_CASE("A mono input returns on both sides, and a mono output on its one", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(1, kRate);
    Block before(2, 1.0f);
    delay.playBypassed(before.pointers.data(), 1, 2);
    Block back(5, 3.0f);
    REQUIRE(delay.advance(back.pointers.data(), 1, 5));
    playEmptied(back);
    delay.blend(0, 5, back.left.data(), back.right.data());
    CHECK(back.left == std::vector<float>{2.0f, 3.0f, 28.0f, 52.5f, 76.5f});
    CHECK(back.right == std::vector<float>{2.0f, 3.0f, -22.0f, -47.5f, -73.5f});

    Block played(5, 8.0f);
    std::fill(played.right.begin(), played.right.end(), 0.5f);
    delay.playBypassed(played.pointers.data(), 1, 5);
    Block mono(5, 13.0f);
    REQUIRE(delay.advance(mono.pointers.data(), 1, 5));
    playEmptied(mono);
    delay.blend(0, 5, mono.left.data(), nullptr);
    CHECK(mono.left == std::vector<float>{12.0f, 13.0f, 35.5f, 57.5f, 79.0f});
    CHECK(mono.right == std::vector<float>{-100.0f, -100.0f, -100.0f, -100.0f, -100.0f});
}

TEST_CASE("No latency, back from a bypass, fades from the input itself", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(0, kRate);
    Block before(2, 1.0f);
    delay.playBypassed(before.pointers.data(), 2, 2);
    Block back(6, 3.0f);
    REQUIRE(delay.advance(back.pointers.data(), 2, 6));
    playEmptied(back);
    delay.blend(0, 6, back.left.data(), back.right.data());
    CHECK(back.left == std::vector<float>{3.0f, 28.0f, 52.5f, 76.5f, 100.0f, 100.0f});
}
