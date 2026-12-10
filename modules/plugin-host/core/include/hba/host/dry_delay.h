// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace hba::host {

// An effect's input delayed by the latency it reports, one line a side. Fed every block, it is what the effect
// plays while the host bypasses it, so the bypassed sound lands where the host's delay compensation expects it
// and turning the bypass on never plays an old buffer.
class StereoDryDelay {
  public:
    // Allocates, so off the audio thread. Holds up to maxDelaySamples and delays by that many, in silence.
    void prepare(int maxDelaySamples) {
        maxDelay_ = std::max(0, maxDelaySamples);
        delay_ = maxDelay_;
        for (auto& line : lines_) {
            line.samples.assign(static_cast<std::size_t>(maxDelay_) + 1u, 0.0f);
            line.write = 0;
        }
    }

    // For an effect whose latency follows its parameters block by block, up to prepare()'s.
    void setDelay(int samples) noexcept HBA_NONBLOCKING { delay_ = std::clamp(samples, 0, maxDelay_); }
    int delay() const noexcept HBA_NONBLOCKING { return delay_; }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& line : lines_)
            std::fill(line.samples.begin(), line.samples.end(), 0.0f);
    }

    // Feeds the first `numChannels` sides (two at most) of a block the effect plays, leaving the block as it is.
    void advance(float* const* channels, int numChannels, int numSamples) noexcept HBA_NONBLOCKING {
        run<false>(channels, numChannels, numSamples);
    }

    // Feeds them and plays in their place what went in delay() samples ago.
    void playBypassed(float* const* channels, int numChannels, int numSamples) noexcept HBA_NONBLOCKING {
        run<true>(channels, numChannels, numSamples);
    }

  private:
    struct Line {
        std::vector<float> samples;
        int write = 0;
    };

    template <bool Bypassed>
    void run(float* const* channels, int numChannels, int numSamples) noexcept HBA_NONBLOCKING {
        const int size = static_cast<int>(lines_[0].samples.size());
        if (size == 0)
            return;
        for (int ch = 0; ch < std::min(numChannels, 2); ++ch) {
            auto& line = lines_[static_cast<std::size_t>(ch)];
            float* data = channels[ch];
            for (int i = 0; i < numSamples; ++i) {
                line.samples[static_cast<std::size_t>(line.write)] = data[i];
                int read = line.write - delay_;
                if (read < 0)
                    read += size;
                if constexpr (Bypassed)
                    data[i] = line.samples[static_cast<std::size_t>(read)];
                line.write = line.write + 1 == size ? 0 : line.write + 1;
            }
        }
    }

    std::array<Line, 2> lines_;
    int maxDelay_ = 0;
    int delay_ = 0;
};

} // namespace hba::host
