// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <atomic>

namespace hba::host {

class PeakSinceLastRead {
  public:
    // The amplitude is the entire message, so the handoff needs no ordering of other memory.
    void publishPeak(float value) noexcept HBA_NONBLOCKING {
        if (!(value > 0.0f))
            return;
        float held = peak_.load(std::memory_order_relaxed);
        while (value > held && !peak_.compare_exchange_weak(held, value, std::memory_order_relaxed)) {
        }
    }

    float takePeak() noexcept { return peak_.exchange(0.0f, std::memory_order_relaxed); }

  private:
    static_assert(std::atomic<float>::is_always_lock_free);
    std::atomic<float> peak_{0.0f};
};

} // namespace hba::host
