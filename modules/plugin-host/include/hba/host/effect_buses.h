// SPDX-License-Identifier: GPL-3.0-or-later
// The main bus layouts every studio effect plays, and the mono track's input widened onto a stereo output.
#pragma once

#include "hba/host/sidechain.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace hba::host {

// Stereo to stereo, mono to mono, and mono to stereo: on a mono track the input plays on both sides, so an
// effect's width, spread, Left/Right and Mid/Side still work. Input bus 1, the sidechain of an effect that has
// one, may be off, mono or stereo. JUCE's AU wrapper lists its channel configurations by asking this, so {1, 2}
// reaches Logic too.
inline bool isEffectLayoutSupported(const juce::AudioProcessor::BusesLayout& layouts) {
    const auto mono = juce::AudioChannelSet::mono();
    const auto stereo = juce::AudioChannelSet::stereo();
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    const bool same = in == out && (in == mono || in == stereo);
    if (!same && !(in == mono && out == stereo))
        return false;
    if (layouts.inputBuses.size() > 1) {
        const auto& sc = layouts.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != mono && sc != stereo)
            return false;
    }
    return true;
}

// Puts a mono main input on both sides of a stereo output, in place, before the effect plays the block.
// JUCE lays the process buffer out bus by bus: with one main input channel the sidechain (input bus 1) starts on
// channel 1, which is also the output's right side. So the sidechain is copied aside first, into room made off the
// audio thread, and the pointers handed back read that copy.
class MonoInputWidener {
  public:
    // Some hosts send longer blocks than prepareToPlay announced, so the room is never less than kMinFrames.
    static constexpr int kMinFrames = 8192;

    void prepare(int maxBlockSize) {
        capacity_ = std::max(kMinFrames, maxBlockSize);
        scratch_.assign(2 * static_cast<std::size_t>(capacity_), 0.0f);
    }

    // Returns how many main channels the effect plays this block: the output bus's, at most the buffer's. scL and
    // scR read the sidechain, or are nullptr when it is off (or, on a mono track, when the host sends a block
    // longer than prepare() made room for: the effect then plays it without its sidechain).
    int widen(const juce::AudioProcessor& proc, juce::AudioBuffer<float>& buffer, const float*& scL, const float*& scR,
              int sidechainBus = 1) noexcept {
        getSidechainPointers(proc, buffer, scL, scR, sidechainBus);
        const int numSamples = buffer.getNumSamples();
        const int outCh = std::min(proc.getChannelCountOfBus(false, 0), buffer.getNumChannels());
        if (proc.getChannelCountOfBus(true, 0) != 1 || outCh < 2)
            return std::max(0, outCh);
        if (scL != nullptr) {
            if (numSamples <= capacity_) {
                float* left = scratch_.data();
                float* right = scR == scL ? left : left + capacity_;
                std::copy_n(scL, numSamples, left);
                if (right != left)
                    std::copy_n(scR, numSamples, right);
                scL = left;
                scR = right;
            } else {
                scL = nullptr;
                scR = nullptr;
            }
        }
        std::copy_n(buffer.getReadPointer(0), numSamples, buffer.getWritePointer(1));
        return outCh;
    }

    int widen(const juce::AudioProcessor& proc, juce::AudioBuffer<float>& buffer) noexcept {
        const float* scL = nullptr;
        const float* scR = nullptr;
        return widen(proc, buffer, scL, scR);
    }

  private:
    std::vector<float> scratch_;
    int capacity_ = 0;
};

} // namespace hba::host
