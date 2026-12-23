// SPDX-License-Identifier: GPL-3.0-or-later
// An instrument as JUCE's own player runs its app, and what it plays with nobody touching it.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cstdint>

namespace hba::host {

// JUCE's player gives an app the time and nothing of a transport. With `transport`, a host playing at 120 BPM.
struct UntouchedHead final : juce::AudioPlayHead {
    bool transport = false;
    std::int64_t samples = 0;

    juce::Optional<PositionInfo> getPosition() const override {
        const double seconds = static_cast<double>(samples) / 48000.0;
        PositionInfo info;
        info.setHostTimeNs(static_cast<std::uint64_t>(seconds * 1.0e9));
        info.setTimeInSamples(samples);
        info.setTimeInSeconds(seconds);
        if (transport) {
            info.setBpm(120.0);
            info.setPpqPosition(seconds * 2.0);
            info.setIsPlaying(true);
        }
        return info;
    }
};

// The processor `make` returns, told it is the app.
template <typename Make> auto makeApp(Make make) {
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    auto processor = make();
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    return processor;
}

struct UntouchedTake {
    float peak = 0.0f;
    int noteOns = 0;
};

// Two seconds with no key held and no control moved.
inline UntouchedTake playUntouched(juce::AudioProcessor& processor, bool transport = false) {
    constexpr int kBlock = 256;
    UntouchedHead head;
    head.transport = transport;
    processor.setPlayHead(&head);
    processor.prepareToPlay(48000.0, kBlock);
    juce::AudioBuffer<float> buffer(
        std::max(processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels()), kBlock);
    juce::MidiBuffer midi;
    UntouchedTake take;
    for (; head.samples < 96000; head.samples += kBlock) {
        buffer.clear();
        midi.clear();
        processor.processBlock(buffer, midi);
        take.peak = std::max(take.peak, buffer.getMagnitude(0, kBlock));
        for (const auto event : midi)
            take.noteOns += event.getMessage().isNoteOn() ? 1 : 0;
    }
    processor.setPlayHead(nullptr);
    return take;
}

} // namespace hba::host
