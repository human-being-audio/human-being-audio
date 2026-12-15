// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace hba::host {

struct StereoPeaks {
    float left = 0.0f;
    float right = 0.0f;
};

// The sample peaks of a block's two sides: what a meter shows of audio no engine reported on, such as what passes
// while the host bypasses an effect.
inline StereoPeaks samplePeaks(const float* left, const float* right, int numSamples) noexcept HBA_NONBLOCKING {
    StereoPeaks peaks;
    for (int i = 0; i < numSamples; ++i) {
        peaks.left = std::max(peaks.left, std::abs(left[i]));
        peaks.right = std::max(peaks.right, std::abs(right[i]));
    }
    return peaks;
}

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
