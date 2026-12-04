// SPDX-License-Identifier: AGPL-3.0-or-later
// Lock-free, zero-allocation in-process Cross-Track Acoustic Field Bus.
// Allows up to 4 named peer buses (Peer 1..4) to stream stereo audio + 24-Band Bark
// spectral telemetry between Conduit instances inside the same DAW host process
// without mutexes, syscalls, or dynamic allocation ([[clang::nonblocking]] safe).
#pragma once

#include "cd/nonblocking.h"
#include "cd/params.h"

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
    std::array<float, kBarkCount> bark{};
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
        for (std::size_t b = 0; b < kBarkCount; ++b)
            bark_[b].store(0.0f, std::memory_order_relaxed);
        rms_.store(0.0f, std::memory_order_relaxed);
        role_.store(0, std::memory_order_relaxed);
        claimPos_.store(0, std::memory_order_release);
        writePos_.store(0, std::memory_order_release);
        heartbeat_.store(0, std::memory_order_release);
    }

    // Lock-free atomic reservation prevents multi-sender index collisions on the same Peer bus.
    void publishAudio(const float* inL, const float* inR, int numSamples, int role, float rms,
                      const std::array<float, kBarkCount>& bark) noexcept HBA_NONBLOCKING {
        if (numSamples <= 0)
            return;
        const std::uint64_t n = static_cast<std::uint64_t>(numSamples);
        const std::uint64_t start = claimPos_.fetch_add(n, std::memory_order_acq_rel);
        for (int i = 0; i < numSamples; ++i) {
            const std::size_t idx = static_cast<std::size_t>(start + static_cast<std::uint64_t>(i)) & kRingMask;
            const float l = (inL != nullptr) ? inL[i] : 0.0f;
            const float r = (inR != nullptr) ? inR[i] : l;
            ringL_[idx].store(l, std::memory_order_relaxed);
            ringR_[idx].store(r, std::memory_order_relaxed);
        }
        for (std::size_t b = 0; b < kBarkCount; ++b)
            bark_[b].store(bark[b], std::memory_order_relaxed);
        rms_.store(rms, std::memory_order_relaxed);
        role_.store(role, std::memory_order_relaxed);

        // Advance committed writePos_ monotonically (wait-free, MSVC-STL nonblocking safe).
        writePos_.fetch_add(n, std::memory_order_release);
        heartbeat_.fetch_add(1, std::memory_order_release);
    }

    // Reads `numSamples` stereo frames without ever rewinding/replaying audio on parallel track threads.
    // Tracks staleness in samples (e.g. 0.5 s) rather than sub-block count so 4096-sample host buffers stay steady.
    bool readAudio(float* outL, float* outR, int numSamples, std::uint64_t& readCursor, std::uint64_t& lastHeartbeat,
                   int& staleSamples, int maxStaleSamples) const noexcept HBA_NONBLOCKING {
        if (numSamples <= 0)
            return false;
        const std::uint64_t hb = heartbeat_.load(std::memory_order_acquire);
        if (hb != lastHeartbeat) {
            lastHeartbeat = hb;
            staleSamples = 0;
        } else {
            staleSamples = std::min(staleSamples + numSamples, maxStaleSamples + 1);
        }
        if (hb == 0 || staleSamples > maxStaleSamples) {
            for (int i = 0; i < numSamples; ++i) {
                outL[i] = 0.0f;
                outR[i] = 0.0f;
            }
            return false;
        }

        const std::uint64_t wp = writePos_.load(std::memory_order_acquire);
        const std::uint64_t n = static_cast<std::uint64_t>(numSamples);

        // Only jump forward if uninitialized or fallen more than half a ring behind writer; never rewind backward!
        if (readCursor == 0 || (wp > readCursor && (wp - readCursor) > kRingSize / 2)) {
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

    PeerSnapshot snapshot(std::uint64_t& seenHeartbeat, int& idleSamples, int stepSamples,
                          int maxIdleSamples) const noexcept HBA_NONBLOCKING {
        PeerSnapshot s{};
        const std::uint64_t hb = heartbeat_.load(std::memory_order_acquire);
        if (hb != seenHeartbeat) {
            seenHeartbeat = hb;
            idleSamples = 0;
        } else {
            idleSamples = std::min(idleSamples + std::max(1, stepSamples), maxIdleSamples + 1);
        }
        s.active = (hb > 0 && idleSamples <= maxIdleSamples);
        s.role = role_.load(std::memory_order_relaxed);
        s.rms = s.active ? rms_.load(std::memory_order_relaxed) : 0.0f;
        for (std::size_t b = 0; b < kBarkCount; ++b)
            s.bark[b] = s.active ? bark_[b].load(std::memory_order_relaxed) : 0.0f;
        return s;
    }

  private:
    std::array<std::atomic<float>, kRingSize> ringL_{};
    std::array<std::atomic<float>, kRingSize> ringR_{};
    std::array<std::atomic<float>, kBarkCount> bark_{};
    std::atomic<float> rms_{0.0f};
    std::atomic<int> role_{0};
    std::atomic<std::uint64_t> claimPos_{0};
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
