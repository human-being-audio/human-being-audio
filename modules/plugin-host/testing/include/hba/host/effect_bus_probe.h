// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: an effect on a mono track with a stereo output, as a host plays it.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>

namespace hba::host {

struct MonoToStereoTake {
    bool auListsIt = false; // JUCE's AU wrapper asks this before it lists {1, 2} among the channel configurations
    bool accepted = false;  // the host's setBusesLayout went through
    int outputChannels = 0;
    bool finite = true;
    double rmsLeft = 0.0;
    double rmsRight = 0.0;
};

// Plays a mono sine through `proc` on a mono-in, stereo-out layout, with the sidechain bus (input bus 1, where the
// effect has one) carrying `sidechain` and a different tone, and measures both output sides once the effect's
// latency has passed.
inline MonoToStereoTake playMonoToStereo(juce::AudioProcessor& proc,
                                         const juce::AudioChannelSet& sidechain = juce::AudioChannelSet::disabled(),
                                         double sampleRate = 48000.0, int blockSize = 256) {
    MonoToStereoTake take;
    auto asked = proc.getBusesLayout();
    asked.inputBuses.getReference(0) = juce::AudioChannelSet::mono();
    asked.outputBuses.getReference(0) = juce::AudioChannelSet::stereo();
    take.auListsIt = proc.checkBusesLayoutSupported(asked);

    auto layout = asked;
    if (layout.inputBuses.size() > 1)
        layout.inputBuses.getReference(1) = sidechain;
    take.accepted = proc.setBusesLayout(layout);
    if (!take.accepted)
        return take;
    take.outputChannels = proc.getMainBusNumOutputChannels();

    proc.prepareToPlay(sampleRate, blockSize);
    const int latency = std::max(0, proc.getLatencySamples());
    const int measured = 8192;
    const int total = latency + measured;
    const int sidechainChannels = layout.inputBuses.size() > 1 ? layout.inputBuses[1].size() : 0;
    juce::AudioBuffer<float> buffer(std::max(1 + sidechainChannels, 2), blockSize);
    juce::MidiBuffer midi;
    double sumL = 0.0, sumR = 0.0;
    int counted = 0;
    constexpr double twoPi = 6.283185307179586;
    for (int start = 0; start < total; start += blockSize) {
        buffer.clear();
        for (int i = 0; i < blockSize; ++i) {
            const double t = static_cast<double>(start + i) / sampleRate;
            buffer.setSample(0, i, static_cast<float>(0.4 * std::sin(twoPi * 220.0 * t)));
            for (int ch = 1; ch <= sidechainChannels; ++ch)
                buffer.setSample(ch, i, static_cast<float>(0.5 * std::sin(twoPi * 97.0 * t)));
        }
        proc.processBlock(buffer, midi);
        midi.clear();
        for (int i = 0; i < blockSize; ++i) {
            const float l = buffer.getSample(0, i);
            const float r = buffer.getSample(1, i);
            take.finite = take.finite && std::isfinite(l) && std::isfinite(r);
            if (start + i >= latency) {
                sumL += static_cast<double>(l) * l;
                sumR += static_cast<double>(r) * r;
                ++counted;
            }
        }
    }
    proc.releaseResources();
    take.rmsLeft = std::sqrt(sumL / std::max(1, counted));
    take.rmsRight = std::sqrt(sumR / std::max(1, counted));
    return take;
}

} // namespace hba::host
