// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <span>

namespace hba::host {

// Audio thread. Renders `bus` in slices that end at each MIDI event, so events land sample-accurately:
// render(offset, count, left, right) fills at most maxFrames frames per call, and handle(message) sees
// every event of up to 3 bytes once, in order (longer ones, i.e. SysEx, are skipped). `offset` counts
// frames from the start of the callback's buffer. A mono bus renders its right channel into monoScratch,
// which caps a slice at monoScratch.size() frames, and outputs the average of the two.
template <typename Render, typename Handle>
void renderMidiBlock(juce::AudioBuffer<float>& bus, const juce::MidiBuffer& midi, std::span<float> monoScratch,
                     int maxFrames, Render render, Handle handle) {
    const int frames = bus.getNumSamples();
    const int channels = bus.getNumChannels();
    if (frames <= 0 || channels <= 0)
        return;
    const bool mono = channels == 1;
    const int capacity = mono ? std::min(maxFrames, static_cast<int>(monoScratch.size())) : maxFrames;
    jassert(capacity > 0);
    if (capacity <= 0)
        return;
    int offset = 0;
    const auto renderUntil = [&](int end) {
        while (offset < end) {
            const int count = std::min(end - offset, capacity);
            auto* left = bus.getWritePointer(0, offset);
            auto* right = mono ? monoScratch.data() : bus.getWritePointer(1, offset);
            render(offset, count, left, right);
            if (mono) {
                for (int i = 0; i < count; ++i)
                    left[i] = 0.5f * (left[i] + right[i]);
            }
            offset += count;
        }
    };
    for (const auto event : midi) {
        if (event.numBytes > 3)
            continue;
        renderUntil(std::clamp(event.samplePosition, offset, frames));
        handle(event.getMessage());
    }
    renderUntil(frames);
}
} // namespace hba::host
