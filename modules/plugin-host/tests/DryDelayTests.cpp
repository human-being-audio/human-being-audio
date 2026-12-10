// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/control.h>
#include <hba/host/dry_delay.h>

#include <catch2/catch_test_macros.hpp>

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

} // namespace

TEST_CASE("A bypassed block plays the input from the latency before", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(3);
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
    delay.prepare(2);
    Block played(3, 1.0f);
    delay.advance(played.pointers.data(), 2, 3);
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
    none.prepare(0);
    none.playBypassed(block.pointers.data(), 2, 3);
    CHECK(block.left == std::vector<float>{1.0f, 2.0f, 3.0f});
}

TEST_CASE("A shorter delay reads the same history, never past the longest", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(4);
    Block fill(6, 1.0f);
    delay.advance(fill.pointers.data(), 2, 6);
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

TEST_CASE("Reset silences both lines", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(2);
    Block fill(4, 1.0f);
    delay.advance(fill.pointers.data(), 2, 4);
    delay.reset();
    Block after(2, 9.0f);
    delay.playBypassed(after.pointers.data(), 2, 2);
    CHECK(after.left == std::vector<float>{0.0f, 0.0f});
    CHECK(after.right == std::vector<float>{0.0f, 0.0f});
}

TEST_CASE("A mono block feeds the left line alone", "[dry-delay]") {
    hba::host::StereoDryDelay delay;
    delay.prepare(1);
    Block mono(3, 1.0f);
    delay.playBypassed(mono.pointers.data(), 1, 3);
    CHECK(mono.left == std::vector<float>{0.0f, 1.0f, 2.0f});
    CHECK(mono.right == std::vector<float>{-1.0f, -2.0f, -3.0f});
}

TEST_CASE("Each side plays what a DelayLine of the latency plays", "[dry-delay]") {
    constexpr int latency = 37;
    hba::host::StereoDryDelay delay;
    delay.prepare(latency);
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
                delay.advance(block.pointers.data(), 2, numSamples);
            CHECK(block.left == expected.left);
            CHECK(block.right == expected.right);
        }
    }
}
