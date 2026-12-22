// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Lock-free, zero-allocation in-process Peer Field Bus for Peak Mantle.
// Publishes master headroom, LUFS, and 24-band Bark spectral masking telemetry across instances
// inside the same host process without mutexes, syscalls, or allocations ([[clang::nonblocking]]).
#pragma once

#include "cr/params.h"

#include <hba/dsp/bark_masking.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace cr {

struct PeerTelemetry {
    bool active = false;
    float momentaryLufs = -120.0f;
    float headroomDb = 0.0f;
    std::array<float, hba::dsp::kBarkCount> barkDb{};
};

class PeerBusSlot {
  public:
    void reset() noexcept HBA_NONBLOCKING {
        momentaryLufs_.store(-120.0f, std::memory_order_relaxed);
        headroomDb_.store(0.0f, std::memory_order_relaxed);
        for (auto& b : barkDb_)
            b.store(-180.0f, std::memory_order_relaxed);
        heartbeat_.store(0, std::memory_order_release);
    }

    void publish(float lufs, float headroomDb,
                 const std::array<float, hba::dsp::kBarkCount>& barkDb) noexcept HBA_NONBLOCKING {
        momentaryLufs_.store(lufs, std::memory_order_relaxed);
        headroomDb_.store(headroomDb, std::memory_order_relaxed);
        for (std::size_t i = 0; i < barkDb_.size(); ++i)
            barkDb_[i].store(barkDb[i], std::memory_order_relaxed);
        heartbeat_.fetch_add(1, std::memory_order_release);
    }

    PeerTelemetry read(std::uint64_t& seenHeartbeat, int& idleSamples, int stepSamples,
                       int maxIdleSamples) const noexcept HBA_NONBLOCKING {
        PeerTelemetry out{};
        const std::uint64_t hb = heartbeat_.load(std::memory_order_acquire);
        if (hb != seenHeartbeat) {
            seenHeartbeat = hb;
            idleSamples = 0;
        } else {
            idleSamples = std::min(idleSamples + std::max(1, stepSamples), maxIdleSamples + 1);
        }
        out.active = (hb > 0 && idleSamples <= maxIdleSamples);
        out.momentaryLufs = out.active ? momentaryLufs_.load(std::memory_order_relaxed) : -120.0f;
        out.headroomDb = out.active ? headroomDb_.load(std::memory_order_relaxed) : 0.0f;
        for (std::size_t i = 0; i < barkDb_.size(); ++i)
            out.barkDb[i] = out.active ? barkDb_[i].load(std::memory_order_relaxed) : -180.0f;
        return out;
    }

  private:
    std::atomic<float> momentaryLufs_{-120.0f};
    std::atomic<float> headroomDb_{0.0f};
    std::array<std::atomic<float>, hba::dsp::kBarkCount> barkDb_{};
    std::atomic<std::uint64_t> heartbeat_{0};
};

class PeerBusRegistry {
  public:
    static PeerBusRegistry& instance() noexcept HBA_NONBLOCKING;

    PeerBusSlot& bus(int index) noexcept HBA_NONBLOCKING {
        const auto idx = static_cast<std::size_t>(std::clamp(index, 0, kPeerBusCount - 1));
        return slots_[idx];
    }

    void resetAll() noexcept HBA_NONBLOCKING {
        for (auto& slot : slots_)
            slot.reset();
    }

  private:
    std::array<PeerBusSlot, kPeerBusCount> slots_{};
};

inline PeerBusRegistry gPeerBusRegistry{};

inline PeerBusRegistry& PeerBusRegistry::instance() noexcept HBA_NONBLOCKING { return gPeerBusRegistry; }

} // namespace cr
