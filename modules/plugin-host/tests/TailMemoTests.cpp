// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/nonblocking.h>
#include <hba/host/tail_memo.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <barrier>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

namespace {

struct Key {
    std::array<std::uint64_t, 4> words{};
};

Key keyOf(std::uint64_t setting) {
    Key key;
    key.words.fill(setting);
    return key;
}

double tailOf(std::uint64_t setting) { return static_cast<double>(setting) + 0.5; }

using Memo = hba::host::TailMemo<Key>;

// The audio thread's calls: a kept tail is read and stored without waiting.
std::optional<double> findOnAudioThread(const Memo& memo, const Key& key) noexcept HBA_NONBLOCKING {
    return memo.find(key);
}
void storeOnAudioThread(Memo& memo, const Key& key, double tail) noexcept HBA_NONBLOCKING { memo.store(key, tail); }

} // namespace

TEST_CASE("A tail memo answers only for the key it kept", "[tail-memo]") {
    Memo memo;
    CHECK_FALSE(findOnAudioThread(memo, Key{}).has_value());
    storeOnAudioThread(memo, keyOf(7), 2.25);
    CHECK(findOnAudioThread(memo, keyOf(7)) == 2.25);
    for (std::size_t w = 0; w < Key{}.words.size(); ++w) {
        Key other = keyOf(7);
        other.words[w] ^= 1u << 20;
        INFO("word " << w);
        CHECK_FALSE(memo.find(other).has_value());
    }
    memo.store(keyOf(8), 3.0);
    CHECK_FALSE(memo.find(keyOf(7)).has_value());
    CHECK(memo.find(keyOf(8)) == 3.0);
}

TEST_CASE("A tail memo works a tail out once for each key in a row", "[tail-memo]") {
    Memo memo;
    int worked = 0;
    const auto ask = [&](std::uint64_t setting) {
        return memo.get(keyOf(setting), [&] {
            ++worked;
            return tailOf(setting);
        });
    };
    CHECK(ask(1) == tailOf(1));
    CHECK(ask(1) == tailOf(1));
    CHECK(worked == 1);
    CHECK(ask(2) == tailOf(2));
    CHECK(ask(1) == tailOf(1));
    CHECK(worked == 3);
}

TEST_CASE("Threads asking and storing at once only ever get the tail of the key they asked with", "[tail-memo]") {
    Memo memo;
    constexpr int kCalls = 200000;
    constexpr std::uint64_t kSettings = 5;
    // A miss is legal on every contested read. Let each worker read the same published key before any can replace it.
    constexpr std::array strides{1u, 2u, 3u};
    memo.store(keyOf(0), tailOf(0));
    std::barrier start(static_cast<std::ptrdiff_t>(strides.size()));
    std::atomic<int> wrong{0}, initialMisses{0};
    const auto run = [&](std::uint64_t stride) {
        for (int i = 0; i < kCalls; ++i) {
            const std::uint64_t setting = (static_cast<std::uint64_t>(i) * stride / 3) % kSettings;
            bool hit = true;
            const double tail = memo.get(keyOf(setting), [&] {
                hit = false;
                return tailOf(setting);
            });
            if (tail != tailOf(setting))
                wrong.fetch_add(1, std::memory_order_relaxed);
            if (i == 0) {
                if (!hit)
                    initialMisses.fetch_add(1, std::memory_order_relaxed);
                start.arrive_and_wait();
            }
        }
    };
    std::vector<std::thread> threads;
    for (const std::uint64_t stride : strides)
        threads.emplace_back(run, stride);
    for (auto& thread : threads)
        thread.join();
    CHECK(wrong.load() == 0);
    CHECK(initialMisses.load() == 0);
}
