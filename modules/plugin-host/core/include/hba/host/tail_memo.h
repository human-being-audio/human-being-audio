// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>
#include <utility>

namespace hba::host {

// The tail an effect last worked out, kept with the key it was worked out for. A host may ask for the tail from the
// audio thread on every block and from the message thread at the same time, while a third thread changes what it
// depends on, and working it out can take a millisecond. find() answers only for the very key the value was stored
// with; neither it nor store() waits, locks or allocates. A call that meets another one storing misses, and works
// the value out itself.
//
// A key is every input as whole numbers in 64-bit words: a float by its bits, a store by a revision read before its
// contents. A revision read first means a value kept under it was worked out from contents at least that new, so a
// change is seen by the first call that reads the next revision.
template <typename Key> class TailMemo {
    static_assert(std::is_trivially_copyable_v<Key> && std::has_unique_object_representations_v<Key> &&
                      sizeof(Key) % sizeof(std::uint64_t) == 0,
                  "A tail's key is 64-bit whole numbers with no padding: keep a float as its bits in one");
    using Words = std::array<std::uint64_t, sizeof(Key) / sizeof(std::uint64_t)>;

  public:
    std::optional<double> find(const Key& key) const noexcept HBA_NONBLOCKING {
        const std::uint64_t before = sequence_.load(std::memory_order_acquire);
        if (before == 0 || (before & 1u) != 0)
            return std::nullopt;
        Words held{};
        for (std::size_t i = 0; i < held.size(); ++i)
            held[i] = words_[i].load(std::memory_order_relaxed);
        const std::uint64_t value = value_.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (sequence_.load(std::memory_order_relaxed) != before)
            return std::nullopt;
        const auto asked = std::bit_cast<Words>(key);
        for (std::size_t i = 0; i < held.size(); ++i)
            if (held[i] != asked[i])
                return std::nullopt;
        return std::bit_cast<double>(value);
    }

    void store(const Key& key, double value) noexcept HBA_NONBLOCKING {
        std::uint64_t at = sequence_.load(std::memory_order_relaxed);
        if ((at & 1u) != 0 || !sequence_.compare_exchange_strong(at, at + 1, std::memory_order_acquire))
            return;
        std::atomic_thread_fence(std::memory_order_release);
        const auto next = std::bit_cast<Words>(key);
        for (std::size_t i = 0; i < next.size(); ++i)
            words_[i].store(next[i], std::memory_order_relaxed);
        value_.store(std::bit_cast<std::uint64_t>(value), std::memory_order_relaxed);
        sequence_.store(at + 2, std::memory_order_release);
    }

    // The kept value for `key`, or work()'s, kept for the next call.
    template <typename Work> double get(const Key& key, Work&& work) {
        if (const auto kept = find(key))
            return *kept;
        const double value = std::forward<Work>(work)();
        store(key, value);
        return value;
    }

  private:
    // Zero before the first store, odd while one writes.
    std::atomic<std::uint64_t> sequence_{0};
    std::array<std::atomic<std::uint64_t>, std::tuple_size_v<Words>> words_{};
    std::atomic<std::uint64_t> value_{0};
};

} // namespace hba::host
