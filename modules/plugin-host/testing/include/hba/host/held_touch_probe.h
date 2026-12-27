// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: what an instrument's editor holds on its stage, through what a host does meanwhile. HOLD stays lit until
// the player presses it again, so the sound behind it must last as long. The test every instrument with Touch Play
// runs.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <concepts>
#include <sstream>
#include <string>

namespace hba::host {

// What is heard wrongly, a line each. `touch` presses and lets go as the editor's stage does.
template <std::invocable<bool> Touch> std::string heldTouchFaults(juce::AudioProcessor& proc, Touch&& touch) {
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 512;
    const auto prepare = [&] {
        proc.setPlayConfigDetails(proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels(), kRate, kBlock);
        proc.prepareToPlay(kRate, kBlock);
    };
    juce::AudioBuffer<float> audio(std::max(proc.getTotalNumInputChannels(), proc.getTotalNumOutputChannels()), kBlock);
    const auto loudestSecond = [&] {
        float peak = 0.0f;
        juce::MidiBuffer midi;
        for (int block = 0; block < static_cast<int>(kRate / kBlock); ++block) {
            audio.clear();
            midi.clear();
            proc.processBlock(audio, midi);
            peak = std::max(peak, audio.getMagnitude(0, kBlock));
        }
        return peak;
    };

    std::ostringstream faults;
    prepare();
    touch(true);
    const float held = loudestSecond();
    if (held < 1.0e-3f)
        return "a touch plays nothing\n";
    const auto expectPlaying = [&](const char* when) {
        for (int second = 0; second < 3; ++second) // no tail of what came before lasts as loud
            if (const float peak = loudestSecond(); peak < 0.05f * held) {
                faults << when << ": silent (" << peak << " against " << held << ")\n";
                return;
            }
    };
    const auto expectSilence = [&](const char* when) {
        float peak = held;
        for (int second = 0; second < 30 && peak > 0.01f * held; ++second)
            peak = loudestSecond();
        if (peak > 0.01f * held)
            faults << when << ": still sounding (" << peak << " against " << held << ")\n";
    };

    proc.reset();
    expectPlaying("held, and the host resets");
    prepare();
    expectPlaying("held, and the host prepares again");
    touch(false);
    expectSilence("let go");

    touch(true);
    proc.reset();
    expectPlaying("pressed as the host resets");
    touch(false);
    proc.reset();
    expectSilence("let go as the host resets");
    return faults.str();
}

} // namespace hba::host
