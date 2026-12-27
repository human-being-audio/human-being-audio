// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Processor.h"
#include "Account.h"
#include <hba/host/editor_scale.h>

namespace afterbar {
Processor::Processor(juce::File settings)
    : SessionProcessor(BusesProperties{}
                           .withInput("Input", juce::AudioChannelSet::stereo(), true)
                           .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      lastKit(std::move(settings)) {
    book.restore(newSong(lastKit.get()));
    auditionLevel = new juce::AudioParameterFloat(juce::ParameterID{"audition", 1}, "Audition level", 0.f, 1.f, 1.f);
    addParameter(auditionLevel);
    if (standaloneApp())
        guide = standaloneGuide;
}

Processor::~Processor() {
    if (running)
        running->stop.request_stop();
    services.finish();
    cancelPendingUpdate();
}

void Processor::begin(std::shared_ptr<Work> work, bool review) {
    if (running)
        throw std::runtime_error("A request is already running.");
    services.run([this, work, review, send = services.request] {
        try {
            // The first request in the process reads the saved key, so a system prompt follows the player's click.
            const auto secret = [&] {
                try {
                    return account->key(work->stop.get_token());
                } catch (...) {
                    work->keyFailed = true;
                    throw;
                }
            }();
            auto submit = [&](const auto& body) {
                if (work->stop.stop_requested())
                    throw std::runtime_error("Cancelled.");
                const bool second = !work->bill.calls.empty();
                work->stage = second ? Stage::reviewing : Stage::waiting;
                auto reply = send(secret, body, work->stop.get_token());
                work->stage = second ? Stage::rechecking : Stage::checking;
                return reply;
            };
            work->result = work->analyse ? discover(work->submitted.lane().selected(), work->bill, submit)
                                         : work->job.write(work->submitted, review, work->bill, submit);
            work->result.receipt = work->receipt().toStdString();
            work->result.checkSize();
        } catch (const std::exception& e) {
            work->error = juce::String::fromUTF8(e.what());
        }
        triggerAsyncUpdate();
    });
    running = std::move(work);
}

void Processor::handleAsyncUpdate() {
    if (!running)
        return;
    auto work = std::move(running);
    if (work->stop.stop_requested()) {
        // Nothing is sent before the stage leaves preparing, the read of the key included.
        work->error = work->stage == Stage::preparing ? "Cancelled." : "Cancelled. Charges may still apply.";
        work->keyFailed = false;
    }
    if (work->error.isEmpty() && !work->analyse) {
        bool changed = false;
        {
            std::lock_guard lock(stateLock);
            auto& result = work->result;
            if (book.get() != work->submitted) {
                result.send = Send::off;
                recovered.push_back(std::move(result));
                work->error = "The project changed meanwhile. Recover take opens the paid result.";
            } else {
                preview.stop();
                try {
                    syncOutput(result);
                } catch (const std::exception& e) {
                    result.send = Send::off;
                    work->bill.warning = "MIDI out stopped. " + std::string(e.what()) + " " + work->bill.warning;
                }
                book.push(result);
                changed = true;
            }
        }
        if (changed)
            updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
    }
    completed = std::move(work);
    if (notifyEditor)
        notifyEditor();
}

static Clock transport(juce::AudioPlayHead* head) {
    if (head) {
        if (auto p = head->getPosition()) {
            const auto meter = p->getTimeSignature();
            return {p->getIsPlaying(),
                    p->getBpm().orFallback(NAN),
                    p->getPpqPosition().orFallback(NAN),
                    p->getPpqPositionOfLastBarStart().orFallback(NAN),
                    meter ? meter->numerator : 0,
                    meter ? meter->denominator : 0};
        }
    }
    return {true, NAN, NAN, NAN, 0, 0};
}

void Processor::monitorInput(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi) {
    if (audio.getNumSamples() > 0)
        hba::host::MonoInputWidener::widenMain(*this, audio);
    if (monitor.enabled.load(std::memory_order_relaxed) && audio.getNumChannels() > 0 && audio.getNumSamples() > 0) {
        monitor.left.publishPeak(audio.getMagnitude(0, 0, audio.getNumSamples()));
        monitor.right.publishPeak(audio.getMagnitude(audio.getNumChannels() - 1, 0, audio.getNumSamples()));
        for (auto event : midi)
            if (event.numBytes == 3 && (event.data[0] & 0xf0) == 0x90 && event.data[2])
                monitor.note.store((event.data[1] << 8) | event.data[2], std::memory_order_relaxed);
    }
}

void Processor::addSent(juce::MidiBuffer& midi, int count) {
    for (int i = 0; i < count; ++i) {
        auto m = output.messages[i];
        unsigned char bytes[]{static_cast<unsigned char>((m.velocity ? 0x90 : 0x80) + m.channel - 1),
                              static_cast<unsigned char>(m.pitch), static_cast<unsigned char>(m.velocity)};
        if (m.pitch < 0)
            midi.addEvent(juce::MidiMessage::pitchWheel(m.channel, m.velocity), m.sample);
        else
            midi.addEvent(bytes, 3, m.sample);
    }
}

void Processor::processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    monitorInput(audio, midi);
    preview.rest(sampleRate.load(), auditionLevel->get());
    // A stopped clock releases every note and wheel still sounding. The releases go before the incoming MIDI, which
    // may play the same keys. A block without room for both passes as it came, since growing it would allocate here, on
    // the audio thread, and the releases wait for the next.
    if (midi.data.size() + output.sounding() * MidiOut::messageBytes <= MidiOut::reservedBytes) {
        if (const int count = output.render(Clock{}, sampleRate.load(), audio.getNumSamples())) {
            passing.clear();
            passing.addEvents(midi, 0, -1, 0);
            midi.clear();
            addSent(midi, count);
            midi.addEvents(passing, 0, -1, 0);
        }
    }
    if (standaloneApp())
        audio.clear();
}

void Processor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    monitorInput(audio, midi);
    BeatWindow recording, playback, sending;
    const auto state = capture.state();
    const auto clock = transport(getPlayHead());
    if ((state == State::waiting || state == State::recording) && audio.getNumChannels() && audio.getNumSamples() &&
        capture.begin(clock, audio.getNumSamples(), sampleRate.load(), &recording)) {
        for (auto event : midi)
            if (event.numBytes == 3)
                capture.midi(event.samplePosition, event.data[0], event.data[1], event.data[2]);
        capture.audio(audio.getReadPointer(0), audio.getReadPointer(audio.getNumChannels() - 1));
        capture.end();
    }
    // The standalone captures the input but never feeds the microphone back to its device.
    if (standaloneApp())
        audio.clear();
    midi.clear();
    addSent(midi, output.render(clock, sampleRate.load(), audio.getNumSamples(), &sending));
    if (audio.getNumChannels() && audio.getNumSamples()) {
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
        const bool hearingPrint =
            preview.mix(left, right, audio.getNumSamples(), sampleRate.load(), &playback, auditionLevel->get());
        if (standaloneApp() && !hearingPrint)
            click.process(recording.end  ? recording
                          : playback.end ? playback
                                         : sending,
                          left, right, audio.getNumSamples());
    }
}

void Processor::getStateInformation(juce::MemoryBlock& state) {
    auto settings = click.settings.load();
    auto bytes = saveSong(book.get(), standaloneApp() ? &settings : nullptr, auditionLevel->get());
    state.replaceAll(bytes.data(), bytes.size());
}
bool Processor::restoreSession(const void* data, int size) {
    try {
        ClickSettings settings;
        float level = 1.f;
        auto song = size > 0 ? readSong({static_cast<const std::uint8_t*>(data), size_t(size)},
                                        standaloneApp() ? &settings : nullptr, &level)
                             : newSong(lastKit.get());
        if (standaloneApp())
            song.send = Send::off;
        *auditionLevel = level;
        std::lock_guard lock(stateLock);
        try {
            syncOutput(song);
            outputMuted = false;
        } catch (const std::runtime_error&) {
            // syncOutput has already sent all-notes-off. Preserve the music even if routing is invalid.
            song.send = Send::off;
            outputMuted = true;
        }
        ++stateRevision;
        if (capture.state() != State::idle)
            cancelCapture.store(true);
        book.restore(std::move(song));
        if (standaloneApp())
            click.settings = settings;
        stateError.store(false);
    } catch (const std::exception&) {
        stateError.store(true);
        return false;
    }
    return true;
}
} // namespace afterbar

juce::File (*afterbar::Processor::playerSettings)() = [] {
    return hba::host::EditorScaleDefault(JucePlugin_Name).file();
};
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new afterbar::Processor(afterbar::Processor::playerSettings());
}
