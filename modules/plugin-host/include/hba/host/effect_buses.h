// SPDX-License-Identifier: GPL-3.0-or-later
// The main bus layouts every studio effect plays, and the mono track's input widened onto a stereo output.
#pragma once

#include "hba/host/dry_delay.h"
#include "hba/host/sidechain.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>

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

// A mono input puts sidechain L on channel 1, also the right output. Widen only the slice the
// engine is about to play, even if the host sent more samples than it announced.
class MonoInputWidener {
  public:
    MonoInputWidener(const juce::AudioProcessor& proc, juce::AudioBuffer<float>& buffer) noexcept
        : buffer_(buffer), channels_(std::min(proc.getChannelCountOfBus(false, 0), buffer.getNumChannels())),
          mono_(proc.getChannelCountOfBus(true, 0) == 1) {
        getSidechainPointers(proc, buffer, scL_, scR_, 1);
    }

    int channels() const noexcept { return channels_; }

    // Feed both delay lines from the main input without touching the sidechain. True on the first block after a
    // bypass (StereoDryDelay::advance).
    [[nodiscard]] bool advance(StereoDryDelay& delay) const noexcept {
        if (channels_ == 0)
            return false;
        auto* const* data = buffer_.getArrayOfWritePointers();
        float* main[]{data[0], mono_ || channels_ == 1 ? data[0] : data[1]};
        return delay.advance(main, channels_, buffer_.getNumSamples());
    }

    // When the output is stereo, the renderer's mono scratch is free for the overlapping input.
    std::pair<const float*, const float*> widen(int offset, int count, const float* left, float* right,
                                                std::span<float> monoScratch) const noexcept {
        const float* l = scL_ ? scL_ + offset : nullptr;
        const float* r = scR_ ? scR_ + offset : nullptr;
        if (mono_) {
            if (channels_ == 2 && l != nullptr) {
                jassert(count <= static_cast<int>(monoScratch.size()));
                std::copy_n(l, count, monoScratch.data());
                l = monoScratch.data();
                if (scL_ == scR_)
                    r = l;
            }
            std::copy_n(left, count, right);
        }
        return {l, r};
    }

    // Bypass and effects without a sidechain can widen the whole block in place.
    static int widenMain(const juce::AudioProcessor& proc, juce::AudioBuffer<float>& buffer) noexcept {
        const int channels = std::min(proc.getChannelCountOfBus(false, 0), buffer.getNumChannels());
        if (channels == 2 && proc.getChannelCountOfBus(true, 0) == 1)
            std::copy_n(buffer.getReadPointer(0), buffer.getNumSamples(), buffer.getWritePointer(1));
        return channels;
    }

  private:
    juce::AudioBuffer<float>& buffer_;
    int channels_;
    bool mono_;
    const float* scL_ = nullptr;
    const float* scR_ = nullptr;
};

} // namespace hba::host
