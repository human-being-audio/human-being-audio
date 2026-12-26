// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lock-free, zero-allocation in-process Cross-Track Acoustic Field Bus.
// Allows up to 4 named peer buses (Peer 1..4) to stream stereo audio + 24-Band Bark
// spectral telemetry between Phase Weld instances inside the same DAW host process
// without mutexes, syscalls, or dynamic allocation ([[clang::nonblocking]] safe).
#pragma once

#include "cd/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace cd {

struct PeerSnapshot {
    bool active = false;
    int role = 0;
    float rms = 0.0f;
};

class FieldBusSlot {
  public:
    // 16384 frames (~341 ms at 48 kHz) safely accommodates large host buffers (2048..8192 samples)
    // and out-of-order parallel DAW track scheduling without wrap or cursor stutter.
    static constexpr std::size_t kRingSize = 16384;
    static constexpr std::size_t kRingMask = kRingSize - 1;
    static_assert((kRingSize & kRingMask) == 0, "FieldBusSlot ring size must be power of two");

    void reset() noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < kRingSize; ++i) {
            ringL_[i].store(0.0f, std::memory_order_relaxed);
            ringR_[i].store(0.0f, std::memory_order_relaxed);
        }
        rms_.store(0.0f, std::memory_order_relaxed);
        role_.store(0, std::memory_order_relaxed);
        ownerId_.store(0, std::memory_order_release);
        publishing_.store(false, std::memory_order_release);
        writePos_.store(0, std::memory_order_release);
        heartbeat_.store(0, std::memory_order_release);
    }

    void releaseOwner(std::uint64_t senderId) noexcept HBA_NONBLOCKING {
        if (senderId == 0)
            return;
        std::uint64_t expected = senderId;
        ownerId_.compare_exchange_strong(expected, 0, std::memory_order_acq_rel);
    }

    // Single-owner wait-free lease + publish guard: prevents concurrent multi-sender uncommitted-read races
    // and 2x sequential concatenation on the same Peer bus.
    void publishAudio(const float* inL, const float* inR, int numSamples, int role, float rms,
                      std::uint64_t senderId = 0) noexcept HBA_NONBLOCKING {
        if (numSamples <= 0)
            return;
        if (senderId != 0) {
            std::uint64_t owner = ownerId_.load(std::memory_order_acquire);
            if (owner != senderId) {
                if (owner != 0)
                    return;
                if (!ownerId_.compare_exchange_strong(owner, senderId, std::memory_order_acq_rel))
                    return;
            }
        }
        if (publishing_.exchange(true, std::memory_order_acquire))
            return;
        const std::uint64_t n = static_cast<std::uint64_t>(numSamples);
        const std::uint64_t start = writePos_.load(std::memory_order_relaxed);
        for (int i = 0; i < numSamples; ++i) {
            const std::size_t idx = static_cast<std::size_t>(start + static_cast<std::uint64_t>(i)) & kRingMask;
            const float l = (inL != nullptr) ? inL[i] : 0.0f;
            const float r = (inR != nullptr) ? inR[i] : l;
            ringL_[idx].store(l, std::memory_order_relaxed);
            ringR_[idx].store(r, std::memory_order_relaxed);
        }
        rms_.store(rms, std::memory_order_relaxed);
        role_.store(role, std::memory_order_relaxed);

        // Publish writePos_ ONLY after every sample in [start, start + n) is written.
        writePos_.store(start + n, std::memory_order_release);
        heartbeat_.fetch_add(1, std::memory_order_release);
        publishing_.store(false, std::memory_order_release);
    }

    // Reads `numSamples` stereo frames without ever rewinding/replaying audio on parallel track threads.
    // Tracks staleness in samples (e.g. 0.5 s) rather than sub-block count so 4096-sample host buffers stay steady.
    bool readAudio(float* outL, float* outR, int numSamples, std::uint64_t& readCursor, std::uint64_t& lastHeartbeat,
                   int& staleSamples, int maxStaleSamples) const noexcept HBA_NONBLOCKING {
        if (numSamples <= 0)
            return false;
        if (!senderPlays(lastHeartbeat, staleSamples, numSamples, maxStaleSamples)) {
            readCursor = 0;
            for (int i = 0; i < numSamples; ++i) {
                outL[i] = 0.0f;
                outR[i] = 0.0f;
            }
            return false;
        }

        const std::uint64_t wp = writePos_.load(std::memory_order_acquire);
        const std::uint64_t n = static_cast<std::uint64_t>(numSamples);

        // Resync if uninitialized, after a bus reset (wp < readCursor), or fallen > half a ring behind writer.
        if (readCursor == 0 || wp < readCursor || (wp - readCursor) > kRingSize / 2) {
            readCursor = wp > n ? wp - n : 0;
        }

        const std::uint64_t avail = (wp > readCursor) ? std::min(n, wp - readCursor) : 0;
        for (std::uint64_t i = 0; i < avail; ++i) {
            const std::size_t idx = static_cast<std::size_t>(readCursor + i) & kRingMask;
            outL[i] = ringL_[idx].load(std::memory_order_relaxed);
            outR[i] = ringR_[idx].load(std::memory_order_relaxed);
        }
        for (std::uint64_t i = avail; i < n; ++i) {
            outL[i] = 0.0f;
            outR[i] = 0.0f;
        }
        readCursor += avail;
        return avail > 0;
    }

    // How many frames have been written since the bus began.
    std::uint64_t written() const noexcept HBA_NONBLOCKING { return writePos_.load(std::memory_order_acquire); }

    // How many blocks have been sent. A reader that starts from here, with its count of silent samples as far below 0
    // as a quiet sender keeps its bus, hears nothing sent before it and lets go of no sender that still plays.
    std::uint64_t heartbeat() const noexcept HBA_NONBLOCKING { return heartbeat_.load(std::memory_order_acquire); }

    PeerSnapshot snapshot(std::uint64_t& seenHeartbeat, int& idleSamples, int stepSamples,
                          int maxIdleSamples) const noexcept HBA_NONBLOCKING {
        PeerSnapshot s{};
        s.active = senderPlays(seenHeartbeat, idleSamples, std::max(1, stepSamples), maxIdleSamples);
        s.role = role_.load(std::memory_order_relaxed);
        s.rms = s.active ? rms_.load(std::memory_order_relaxed) : 0.0f;
        return s;
    }

  private:
    // Whether the sender has played within `limit` samples, as this reader counts them; one that has not gives up its
    // bus. Below 0 the reader has yet to hear it at all.
    bool senderPlays(std::uint64_t& lastHeartbeat, int& silentSamples, int step,
                     int limit) const noexcept HBA_NONBLOCKING {
        const std::uint64_t hb = heartbeat();
        if (hb != lastHeartbeat) {
            lastHeartbeat = hb;
            silentSamples = 0;
        } else if (silentSamples < 0 && silentSamples + step < 0) {
            silentSamples += step;
            return false;
        } else {
            silentSamples = silentSamples < 0 ? limit + 1 : std::min(silentSamples + step, limit + 1);
        }
        if (silentSamples > limit) {
            std::uint64_t owner = ownerId_.load(std::memory_order_acquire);
            if (owner != 0 && heartbeat() == hb)
                ownerId_.compare_exchange_strong(owner, 0, std::memory_order_acq_rel);
            return false;
        }
        return hb > 0;
    }

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "FieldBusSlot requires lock-free 64-bit atomics");
    static_assert(std::atomic<bool>::is_always_lock_free, "FieldBusSlot requires lock-free bool atomics");
    std::array<std::atomic<float>, kRingSize> ringL_{};
    std::array<std::atomic<float>, kRingSize> ringR_{};
    std::atomic<float> rms_{0.0f};
    std::atomic<int> role_{0};
    mutable std::atomic<std::uint64_t> ownerId_{0};
    std::atomic<bool> publishing_{false};
    std::atomic<std::uint64_t> writePos_{0};
    std::atomic<std::uint64_t> heartbeat_{0};
};

class FieldBusRegistry {
  public:
    FieldBusRegistry() = default;

    static FieldBusRegistry& instance() noexcept HBA_NONBLOCKING;

    FieldBusSlot& bus(int index) noexcept HBA_NONBLOCKING {
        const std::size_t idx = static_cast<std::size_t>(std::clamp(index, 0, kPeerBusCount - 1));
        return slots_[idx];
    }

    const FieldBusSlot& bus(int index) const noexcept HBA_NONBLOCKING {
        const std::size_t idx = static_cast<std::size_t>(std::clamp(index, 0, kPeerBusCount - 1));
        return slots_[idx];
    }

    void resetAll() noexcept HBA_NONBLOCKING {
        for (auto& slot : slots_)
            slot.reset();
    }

  private:
    std::array<FieldBusSlot, kPeerBusCount> slots_{};
};

inline FieldBusRegistry gFieldBusRegistry{};

inline FieldBusRegistry& FieldBusRegistry::instance() noexcept HBA_NONBLOCKING { return gFieldBusRegistry; }

} // namespace cd
