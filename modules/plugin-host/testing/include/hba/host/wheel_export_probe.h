// SPDX-License-Identifier: GPL-3.0-or-later
// For tests: the WAV dragged out of an instrument plays the mod wheel where the player has it. The test every
// instrument whose model has prepareWavBounce runs.
#pragma once

#include <hba/core/wav.h>
#include <hba/host/message_thread.h>
#include <hba/kit/model.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <cstdio>
#include <string>
#include <vector>

namespace hba::host {

// What the files play wrongly, empty when nothing is. Each of `destinations` is moved by the wheel (`wheelSource`, the
// matrix's index of it) and then by Macro 2 at the top of its travel, which has to make the same file: so name one a
// note reads as it starts beside one that moves while it sounds. A wheel no route reads has to play Macro 1.
template <typename Processor, typename Model>
std::vector<std::string> probeWheelExport(Processor& processor, Model& instrument, int wheelSource,
                                          const std::vector<int>& destinations) {
    std::puts("[hba-probe] probeWheelExport");
    using State = decltype(instrument.bounceState());
    using Audio = std::vector<float>;
    hba::kit::Model& model = instrument; // whose parameters go by index
    std::vector<std::string> faults;
    const auto wheel = [&](int position) {
        juce::AudioBuffer<float> audio(processor.getTotalNumOutputChannels(), 256);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, position), 0);
        processor.processBlock(audio, midi);
    };
    const auto macro = [&](int k, bool up) {
        const int id = model.macroParam(k);
        model.begin(id);
        model.set(id, up ? model.param(id).max : model.param(id).min);
        model.end(id);
    };
    const auto route = [&](int source, int dest) {
        hba::kit::Route only;
        only.source = source;
        only.dest = dest;
        only.amount = 0.5f;
        model.beginMatrixEdit();
        for (int slot = 0; slot < model.routeSlots(); ++slot)
            model.setRoute(slot, slot == 0 ? only : hba::kit::Route{});
        model.endMatrixEdit();
    };
    const auto exported = [&](const std::string& what) {
        instrument.prepareWavBounce(true);
        runMessageThreadUntil([&] { return instrument.bounceState() != State::rendering; }, 30.0);
        if (instrument.bounceState() != State::ready) {
            faults.push_back("no file was made with " + what);
            return Audio{};
        }
        const auto file = processor.bouncer.file();
        const auto wav = hba::core::readWav(file.getFullPathName().toStdString());
        file.deleteFile();
        return wav ? wav->interleaved : Audio{};
    };
    macro(0, false);
    macro(1, false);
    for (const int dest : destinations) {
        const std::string name(model.param(dest).name);
        route(wheelSource, dest);
        wheel(0);
        const auto down = exported("the wheel down on " + name);
        wheel(127);
        if (instrument.bounceState() == State::ready)
            faults.push_back("the file made before the wheel moved " + name + " is still offered");
        const auto up = exported("the wheel up on " + name);
        if (up == down)
            faults.push_back("the wheel's route to " + name + " is not in the file");
        route(model.macroSource(1), dest);
        wheel(0);
        macro(1, true);
        if (exported("Macro 2 up on " + name) != up)
            faults.push_back("the wheel moves " + name + " otherwise than a macro does");
        macro(1, false);
    }
    const int dest = destinations.front();
    route(model.macroSource(0), dest);
    wheel(127);
    const auto played = exported("the wheel on Macro 1");
    wheel(0);
    if (exported("Macro 1 down") == played)
        faults.push_back("a wheel no route reads does not play Macro 1 in the file");
    macro(0, true);
    if (exported("Macro 1 up") != played)
        faults.push_back("the wheel plays Macro 1 otherwise than Macro 1 does");
    return faults;
}

} // namespace hba::host
