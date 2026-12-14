// SPDX-License-Identifier: GPL-3.0-or-later
// Thread-safe message-to-audio mailbox using a try-lock on the audio thread.
#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace hba::host {

template <typename T> class StateMailbox {
    // pull() copies T on the audio thread under a spin lock: the copy must not allocate or lock.
    static_assert(std::is_trivially_copyable_v<T>, "StateMailbox payloads are copied on the audio thread");

  public:
    StateMailbox() = default;
    explicit StateMailbox(const T& initial) : value_(initial) {}

    // Message thread.
    T get() const {
        const juce::SpinLock::ScopedLockType scoped(lock_);
        return value_;
    }

    // Message thread: runs fn(const T&) under the lock and returns its result by value, so a caller
    // that needs one field does not copy the whole payload. Keep fn short; the audio thread's
    // try-lock pull skips a block while it runs.
    template <typename Fn> auto read(Fn&& fn) const {
        const juce::SpinLock::ScopedLockType scoped(lock_);
        return std::forward<Fn>(fn)(std::as_const(value_));
    }

    // Message thread: set() replaces the value and modify() edits it in place under the lock; both mark
    // it for the audio thread's next pull() and count a revision.
    void set(const T& next) {
        const juce::SpinLock::ScopedLockType scoped(lock_);
        value_ = next;
        dirty_.store(true, std::memory_order_release);
        revision_.fetch_add(1, std::memory_order_release);
    }

    template <typename Fn> void modify(Fn&& fn) {
        const juce::SpinLock::ScopedLockType scoped(lock_);
        fn(value_);
        dirty_.store(true, std::memory_order_release);
        revision_.fetch_add(1, std::memory_order_release);
    }

    // Any thread: how many times set() or modify() has run. A get() after it returns a value at least that new.
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }

    // Audio thread: non-blocking try-lock pull. Returns true if new data was copied; a contended lock
    // returns false and the value stays pending. The first pull after construction always copies.
    bool pull(T& destination) noexcept {
        if (!dirty_.load(std::memory_order_acquire))
            return false;
        const juce::SpinLock::ScopedTryLockType scoped(lock_);
        if (!scoped.isLocked())
            return false;
        destination = value_;
        dirty_.store(false, std::memory_order_release);
        return true;
    }

  private:
    T value_{};
    mutable juce::SpinLock lock_;
    std::atomic<bool> dirty_{true};
    std::atomic<std::uint64_t> revision_{0};
};

} // namespace hba::host
