// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the audio thread hands to the thread that talks to the Screen: fixed-size records in lock-free rings, one
// producer and one consumer each. Nothing here allocates, locks or makes a system call.
#pragma once

#include "st/heard.h"
#include "st/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace st {

template <typename T, std::size_t Capacity> class Ring {
    static_assert(std::is_trivially_copyable_v<T>, "a ring's records are copied on the audio thread");

  public:
    // Audio thread. Drops the record if the consumer has fallen a whole ring behind.
    bool push(const T& record) noexcept HBA_NONBLOCKING {
        const auto head = head_.load(std::memory_order_relaxed);
        const auto next = (head + 1) % Capacity;
        if (next == tail_.load(std::memory_order_acquire)) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        records_[head] = record;
        head_.store(next, std::memory_order_release);
        return true;
    }

    // The consumer's thread.
    bool pop(T& record) noexcept {
        const auto tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire))
            return false;
        record = records_[tail];
        tail_.store((tail + 1) % Capacity, std::memory_order_release);
        return true;
    }

    std::uint64_t dropped() const noexcept { return dropped_.load(std::memory_order_relaxed); }

  private:
    std::array<T, Capacity> records_{};
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};
    std::atomic<std::uint64_t> dropped_{0};
};

// One audio block, or one note in it. A block's record comes before its notes'.
struct Event {
    enum class Type : std::uint8_t { block, noteOn, noteOff, allNotesOff };

    Type type = Type::block;
    std::uint8_t note = 0;
    std::uint8_t channel = 0;
    std::uint8_t sigNumerator = 4;
    std::uint8_t sigDenominator = 4;
    bool playing = false;
    float velocity = 0.0f;
    float level = 0.0f; // the RMS of the block's sound
    double ppq = 0.0;   // quarter notes at this event
    double bpm = 120.0;
    std::int64_t micros = 0; // the wall clock at this event, microseconds since the Unix epoch
    std::int64_t frame = -1; // the block's first sample in the sound stream, or -1 with no sound
    std::array<float, kKnobCount> knobs{};
};

// The sound at the plug-in's input on its way to the Screen, interleaved stereo: about 2.7 s at 48 kHz.
class SampleRing {
  public:
    // Audio thread. Takes the whole block or none of it.
    bool push(const float* left, const float* right, int frames) noexcept HBA_NONBLOCKING {
        const auto head = head_.load(std::memory_order_relaxed);
        const auto count = static_cast<std::uint64_t>(frames) * 2;
        if (kCapacity - (head - tail_.load(std::memory_order_acquire)) < count)
            return false;
        for (std::uint64_t i = 0; i < count; i += 2) {
            samples_[(head + i) & kMask] = left[i / 2];
            samples_[(head + i + 1) & kMask] = right[i / 2];
        }
        head_.store(head + count, std::memory_order_release);
        return true;
    }

    // The consumer's thread. Copies up to `most` samples out and returns how many.
    std::size_t pop(float* out, std::size_t most) noexcept {
        const auto tail = tail_.load(std::memory_order_relaxed);
        const auto count = std::min<std::uint64_t>(most, head_.load(std::memory_order_acquire) - tail);
        for (std::uint64_t i = 0; i < count; ++i)
            out[i] = samples_[(tail + i) & kMask];
        tail_.store(tail + count, std::memory_order_release);
        return static_cast<std::size_t>(count);
    }

    // Any thread: the frames taken in since the start.
    std::uint64_t framesPushed() const noexcept { return head_.load(std::memory_order_acquire) / 2; }

  private:
    static constexpr std::uint64_t kCapacity = 1U << 18;
    static constexpr std::uint64_t kMask = kCapacity - 1;
    std::array<float, kCapacity> samples_{};
    std::atomic<std::uint64_t> head_{0};
    std::atomic<std::uint64_t> tail_{0};
};

// Everything one plug-in sends.
struct Wire {
    Ring<Event, 4096> events;
    Ring<Heard, 64> heard;
    SampleRing samples;
};

} // namespace st
