// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <vector>

namespace hba::host::test {

// Compare the exact audio from one finger with and without messages sent to its neighbour.
template <typename Processor> void probeMemberIsolation() {
    juce::ScopedJuceInitialiser_GUI gui;
    using Midi = juce::MidiMessage;
    const auto render = [](int pedal, int controller, int pressure = 0) {
        auto p = std::make_unique<Processor>();
        p->mpe.set(true);
        p->prepareToPlay(48000, 128);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> block(2, 128);
        std::vector<float> take;
        for (int i = 0; i < 96; ++i) {
            midi.clear();
            block.clear();
            if (i == 6)
                midi.addEvent(Midi::noteOn(2, 53, 0.81f), 0);
            if (i == 22 && pedal)
                midi.addEvent(Midi::controllerEvent(pedal, 64, 127), 0);
            if (i == 29 && pressure)
                midi.addEvent(Midi::aftertouchChange(pressure, 53, 117), 0);
            if (i == 32 && controller)
                midi.addEvent(Midi::controllerEvent(3, controller, 0), 0);
            if (i == 49)
                midi.addEvent(Midi::noteOff(2, 53), 0);
            p->processBlock(block, midi);
            take.insert(take.end(), block.getReadPointer(0), block.getReadPointer(0) + 128);
        }
        return take;
    };
    const auto released = render(0, 0);
    CHECK((released == render(3, 0)));
    CHECK((released == render(0, 123)));
    CHECK((released == render(0, 120)));
    CHECK((released == render(0, 0, 3)));
    CHECK((render(0, 0, 2) == render(0, 121, 2)));
    const auto held = render(2, 0);
    CHECK((held != released));
    CHECK((held == render(1, 0)));
    CHECK((held == render(2, 121)));
}

} // namespace hba::host::test
