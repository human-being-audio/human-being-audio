// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: the keys an effect holds, as two channels play them into it. A one-shot Motion lane waits at its Sustain
// point while a key is down and plays on to its end once the last is up, so its phase says which the engine believes.
// The host plays throughout, as a product may let its lanes rest while nothing does. The test every effect that takes
// notes runs.
#pragma once

#include <hba/dsp/lane_math.h>
#include <hba/host/render_quality_probe.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>
#include <concepts>
#include <initializer_list>
#include <sstream>
#include <string>

namespace hba::host {

// What the effect believes wrongly, a line each. `phase` reads the first lane's phase, 0 to 1, from the engine's
// report of the block just played.
template <std::invocable Phase> std::string heldKeyFaults(juce::AudioProcessor& proc, Phase&& phase) {
    setParameter(proc, "mod1On", 1.0f);
    setParameter(proc, "mod1Mode", static_cast<float>(hba::dsp::LaneMode::oneShot));
    setParameter(proc, "mod1Rate", 7.0f);
    setParameter(proc, "mod1Sustain", 0.5f);
    proc.setPlayConfigDetails(proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels(), 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);

    struct Rolling final : juce::AudioPlayHead {
        double ppq = 0.0;
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo now;
            now.setIsPlaying(true);
            now.setBpm(120.0);
            now.setPpqPosition(ppq);
            return now;
        }
    } host;
    proc.setPlayHead(&host);

    juce::AudioBuffer<float> audio(std::max(proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels()), 512);
    const auto play = [&](std::initializer_list<juce::MidiMessage> messages, int blocks) {
        juce::MidiBuffer midi;
        for (const auto& message : messages)
            midi.addEvent(message, 0);
        for (int block = 0; block < blocks; ++block) {
            audio.clear();
            proc.processBlock(audio, midi);
            midi.clear();
            host.ppq += 512.0 * 2.0 / 48000.0;
        }
        return static_cast<double>(phase());
    };
    const auto on = [](int note, int channel) { return juce::MidiMessage::noteOn(channel, note, 0.8f); };
    const auto off = [](int note, int channel) { return juce::MidiMessage::noteOff(channel, note); };

    std::ostringstream faults;
    const auto expect = [&](const char* when, bool down, std::initializer_list<juce::MidiMessage> messages,
                            int blocks = 200) {
        const double at = play(messages, blocks);
        if (down ? std::abs(at - 0.5) > 1.0e-3 : at < 0.99)
            faults << when << ": the lane is at " << at << ", as if " << (down ? "no" : "a") << " key were down\n";
    };
    expect("a key pressed on two channels", true, {on(60, 1), on(60, 2)});
    expect("the first of them let go", true, {off(60, 1)});
    expect("both let go", false, {off(60, 2)});
    expect("a key pressed twice on one channel, then let go once", false, {on(60, 1), on(60, 1), off(60, 1)});
    expect("a note-off for a key that is up", false, {off(61, 1)}, 1);
    expect("all notes off with every key up", false, {juce::MidiMessage::allNotesOff(1)}, 1);
    expect("a key held", true, {on(64, 3)});
    expect("a note-off for another key", true, {off(65, 3)});
    expect("all notes off", false, {juce::MidiMessage::allNotesOff(1)});
    proc.setPlayHead(nullptr);
    return faults.str();
}

} // namespace hba::host
