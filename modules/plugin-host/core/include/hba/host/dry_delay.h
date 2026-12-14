// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace hba::host {

// An effect's input delayed by the latency it reports, one line a side. Fed every block, it is what the effect
// plays while the host bypasses it, so the bypassed sound lands where the host's delay compensation expects it
// and turning the bypass on never plays an old buffer.
//
// It also carries the effect back from a bypass. advance() answers true on the first block the effect plays after
// one, and the effect empties what its engine holds (its echoes, rings and envelopes are from before the bypass).
// An emptied engine plays nothing until its own latency has passed, so blend() plays this delayed input until then
// and fades to the engine over 4 ms.
//
// Nothing clears the lines but prepare(): JUCE's AU wrapper resets an effect as the host turns its bypass on, and
// what the bypass then plays is this history. Cleared there, the bypassed sound would start with the latency's
// length of silence.
class StereoDryDelay {
  public:
    static constexpr double kFadeSeconds = 0.004;

    // Allocates, so off the audio thread. Holds up to maxDelaySamples and delays by that many, in silence.
    void prepare(int maxDelaySamples, double sampleRate) {
        maxDelay_ = std::max(0, maxDelaySamples);
        delay_ = maxDelay_;
        fade_ = std::max(1, static_cast<int>(std::lround(kFadeSeconds * sampleRate)));
        for (auto& line : lines_) {
            line.samples.assign(static_cast<std::size_t>(maxDelay_) + 1u, 0.0f);
            line.held.assign(static_cast<std::size_t>(maxDelay_ + fade_), 0.0f);
            line.write = 0;
        }
        bypassed_ = false;
        returnLeft_ = returnStart_ = returnCount_ = 0;
    }

    // For an effect whose latency follows its parameters block by block, up to prepare()'s.
    void setDelay(int samples) noexcept HBA_NONBLOCKING { delay_ = std::clamp(samples, 0, maxDelay_); }
    int delay() const noexcept HBA_NONBLOCKING { return delay_; }

    // Feeds the first `numChannels` sides (two at most) of a block the effect plays, leaving the block as it is.
    // True on the first block after a bypass: empty the engine before it plays this block.
    [[nodiscard]] bool advance(float* const* channels, int numChannels, int numSamples) noexcept HBA_NONBLOCKING {
        const bool returning = bypassed_;
        if (returning) {
            bypassed_ = false;
            returnLeft_ = delay_ + fade_;
        }
        returnStart_ = returnLeft_;
        returnCount_ = lines_[0].held.empty() ? 0 : std::clamp(numSamples, 0, returnLeft_);
        run<Mode::play>(channels, numChannels, numSamples);
        returnLeft_ -= returnCount_;
        return returning;
    }

    // Feeds them and plays in their place what went in delay() samples ago.
    void playBypassed(float* const* channels, int numChannels, int numSamples) noexcept HBA_NONBLOCKING {
        bypassed_ = true;
        returnLeft_ = returnStart_ = returnCount_ = 0;
        run<Mode::bypass>(channels, numChannels, numSamples);
    }

    // After the engine has played samples [offset, offset + count) of the block advance() last fed, into `left` and
    // `right` (null for a mono output): while the effect returns from a bypass, the delayed input until the engine's
    // latency has passed, then a fade to the engine. Anywhere else, the block is left as it is.
    void blend(int offset, int count, float* left, float* right) const noexcept HBA_NONBLOCKING {
        const int returning = std::min(offset + count, returnCount_) - offset;
        if (returning <= 0)
            return;
        const float* heldLeft = lines_[0].held.data() + offset;
        const float* heldRight = (fedSides_ > 1 ? lines_[1] : lines_[0]).held.data() + offset;
        const float fade = static_cast<float>(fade_);
        for (int i = 0; i < returning; ++i) {
            const float dry = std::min(1.0f, static_cast<float>(returnStart_ - offset - i) / fade);
            left[i] = dry * heldLeft[i] + (1.0f - dry) * left[i];
            if (right != nullptr)
                right[i] = dry * heldRight[i] + (1.0f - dry) * right[i];
        }
    }

  private:
    enum class Mode { play, bypass };

    struct Line {
        std::vector<float> samples;
        std::vector<float> held; // the delayed input of the block that returns from a bypass, for blend()
        int write = 0;
    };

    template <Mode M> void run(float* const* channels, int numChannels, int numSamples) noexcept HBA_NONBLOCKING {
        const int size = static_cast<int>(lines_[0].samples.size());
        if (size == 0)
            return;
        fedSides_ = std::clamp(numChannels, 0, 2);
        for (int ch = 0; ch < fedSides_; ++ch) {
            auto& line = lines_[static_cast<std::size_t>(ch)];
            float* data = channels[ch];
            for (int i = 0; i < numSamples; ++i) {
                line.samples[static_cast<std::size_t>(line.write)] = data[i];
                int read = line.write - delay_;
                if (read < 0)
                    read += size;
                const float delayed = line.samples[static_cast<std::size_t>(read)];
                if constexpr (M == Mode::bypass)
                    data[i] = delayed;
                else if (i < returnCount_)
                    line.held[static_cast<std::size_t>(i)] = delayed;
                line.write = line.write + 1 == size ? 0 : line.write + 1;
            }
        }
    }

    std::array<Line, 2> lines_;
    int maxDelay_ = 0;
    int delay_ = 0;
    int fade_ = 1;
    int fedSides_ = 0;
    bool bypassed_ = false;
    int returnLeft_ = 0;  // samples of the return from bypass still to play, at the next block
    int returnStart_ = 0; // returnLeft_ as this block began
    int returnCount_ = 0; // samples of this block inside the return
};

} // namespace hba::host
