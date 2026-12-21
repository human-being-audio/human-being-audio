// SPDX-License-Identifier: GPL-3.0-or-later
// MIDI an instrument's own editor plays (a playing surface under the fingers), handed to the audio thread without
// a lock: the message thread pushes short messages, the processor drains them at the start of its block and plays
// them as it plays its MIDI input. An instrument that plays MPE is played with MPE's messages, a finger a channel.
//
// One thread pushes and one drains. A queue the audio thread has stopped draining fills: a push then fails, and the
// next drain says a message was lost and empties the queue, so the processor silences its notes and none is left
// without its note-off, sounding or still waiting to be played.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace hba::host {

class PlayedMidi {
  public:
    // Ten fingers bending and sliding at a 120 Hz display send about 2,400 messages a second, and a block drains
    // them every few milliseconds.
    static constexpr std::size_t kCapacity = 1024;
    static_assert((kCapacity & (kCapacity - 1)) == 0);
    static_assert(std::atomic<std::size_t>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);

    // The message thread. False when the message was lost.
    bool push(std::uint8_t status, std::uint8_t data1, std::uint8_t data2) noexcept HBA_NONBLOCKING {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        if (tail - head_.load(std::memory_order_acquire) == kCapacity) {
            lost_.store(true, std::memory_order_release);
            return false;
        }
        slots_[tail & (kCapacity - 1)] = static_cast<std::uint32_t>(status) | (static_cast<std::uint32_t>(data1) << 8) |
                                         (static_cast<std::uint32_t>(data2) << 16);
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    // The audio thread: handle(status, data1, data2) for each message, in the order pushed. False when a message
    // was lost since the last drain: those pushed before the drain began have been handled, and the rest are gone.
    template <typename Handle> [[nodiscard]] bool drain(Handle&& handle) noexcept {
        const std::size_t tail = tail_.load(std::memory_order_acquire);
        std::size_t head = head_.load(std::memory_order_relaxed);
        for (; head != tail; ++head) {
            const std::uint32_t packed = slots_[head & (kCapacity - 1)];
            handle(static_cast<std::uint8_t>(packed), static_cast<std::uint8_t>(packed >> 8),
                   static_cast<std::uint8_t>(packed >> 16));
        }
        head_.store(head, std::memory_order_release);
        if (!lost_.exchange(false, std::memory_order_acq_rel))
            return true;
        // Every message pushed before the lost one is in the queue by now, and one of them may be the note-on
        // whose note-off it was.
        head_.store(tail_.load(std::memory_order_acquire), std::memory_order_release);
        return false;
    }

  private:
    std::array<std::uint32_t, kCapacity> slots_{};
    std::atomic<std::size_t> head_{0};
    std::atomic<std::size_t> tail_{0};
    std::atomic<bool> lost_{false};
};

} // namespace hba::host
