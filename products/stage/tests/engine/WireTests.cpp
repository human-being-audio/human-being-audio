// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "st/wire.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <numeric>
#include <thread>
#include <vector>

TEST_CASE("A ring hands over every record in order across threads", "[wire]") {
    const auto ring = std::make_unique<st::Ring<int, 128>>();
    constexpr int kCount = 200000;
    std::thread producer([&] {
        for (int i = 0; i < kCount;)
            if (ring->push(i))
                ++i;
            else
                std::this_thread::yield();
    });
    int expected = 0;
    bool ordered = true;
    while (expected < kCount) {
        int got = 0;
        if (!ring->pop(got)) {
            std::this_thread::yield();
            continue;
        }
        ordered = ordered && got == expected;
        ++expected;
    }
    producer.join();
    CHECK(ordered);
}

TEST_CASE("A full ring drops the newest, counts it, and keeps what it holds", "[wire]") {
    const auto ring = std::make_unique<st::Ring<int, 4>>();
    CHECK(ring->push(1));
    CHECK(ring->push(2));
    CHECK(ring->push(3));
    CHECK_FALSE(ring->push(4));
    CHECK(ring->dropped() == 1);
    int got = 0;
    CHECK(ring->pop(got));
    CHECK(got == 1);
}

TEST_CASE("The sample ring takes whole blocks or none, across its wrap", "[wire]") {
    const auto ring = std::make_unique<st::SampleRing>();
    std::vector<float> left(1000), right(1000), out(2000);
    std::iota(left.begin(), left.end(), 0.0f);
    std::iota(right.begin(), right.end(), 5000.0f);
    for (int round = 0; round < 400; ++round) { // past the ring's 262144 samples
        REQUIRE(ring->push(left.data(), right.data(), 1000));
        REQUIRE(ring->pop(out.data(), out.size()) == 2000);
        REQUIRE(out[0] == 0.0f);
        REQUIRE(out[1] == 5000.0f);
        REQUIRE(out[1999] == 5999.0f);
    }
    int blocks = 0;
    while (ring->push(left.data(), right.data(), 1000))
        ++blocks;
    CHECK(blocks == 131);
    CHECK(ring->framesPushed() == 531000); // a block it refuses is not counted
}
