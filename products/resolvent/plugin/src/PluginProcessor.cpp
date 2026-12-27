// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>

namespace cn {

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "Resolvent", hba::host::makeParameterLayout(kParams)),
      curves(state, defaultModCurves(), juce::Identifier("ResolventModCurves"), true), modulation(state),
      presets(state, curves, modulation), values_(state, kParams) {}

PluginProcessor::~PluginProcessor() = default;

double PluginProcessor::getTailLengthSeconds() const { return engine_.tailSeconds(currentParams(), playedRoutes()); }

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    cpuLoad.prepare(sampleRate_);
    blockSize_ = std::max(1, samplesPerBlock);
    const auto scratchSize = static_cast<std::size_t>(std::max(4096, blockSize_));
    monoScratchR_.assign(scratchSize, 0.0f);
    inScratchL_.assign(scratchSize, 0.0f);
    inScratchR_.assign(scratchSize, 0.0f);
    analysis.setSampleRate(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    engine_.prepare(sampleRate_, blockSize_);
    fingers_.clear();
    midiParser_.reset();
    midiParser_.setMpe(mpe.on());
    engine_.setModCurves(curves.all());
    engine_.setRoutes(midiLearn().depths.prepared(modulation, audioRoutes_));
    dryDelay_.prepare(engine_.latencySamples(), sampleRate_);
    setLatencySamples(engine_.latencySamples());
    analysis.setLatency(engine_.latencySamples());
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isEffectLayoutSupported(layouts);
}

Transport PluginProcessor::readTransport() const {
    Transport transport;
    hba::host::readHostTransport(getPlayHead(), transport);
    return transport;
}

void PluginProcessor::syncMpe() noexcept {
    if (midiParser_.mpe() == mpe.on())
        return;
    engine_.allNotesOff();
    engine_.letGoOfHeld();
    engine_.pitchBend(0);
    engine_.setAftertouch(0);
    fingers_.clear();
    midiParser_.reset();
    midiParser_.setMpe(mpe.on());
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        hba::dsp::ExpressiveChord& chord;
        int channel;
        int ch; // zero for ordinary MIDI
        void onNoteOn(int note, float velocity) noexcept {
            if (ch > 1)
                chord.noteOn(ch, note, velocity);
            else
                engine.noteOn(note, channel);
        }
        void onNoteOff(int note, float lift) noexcept {
            if (ch > 1)
                chord.noteOff(ch, note, lift);
            else
                engine.noteOff(note, channel);
        }
        void onPitchBend(float semitones) noexcept {
            if (ch > 1)
                chord.bend(ch, semitones);
            else
                engine.pitchBend(semitones);
        }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept {
            if (ch <= 1)
                engine.setModWheel(norm01);
        }
        void onSustain(bool down) noexcept { chord.sustain(ch, down); }
        void onTimbre(float amount) noexcept {
            if (ch > 1)
                chord.slide(ch, 2 * amount - 1);
        }
        void onChannelPressure(float norm01) noexcept { onPolyAftertouch(-1, norm01); }
        void onPolyAftertouch(int note, float norm01) noexcept {
            if (ch > 1)
                chord.pressure(ch, norm01, note);
            else
                engine.setAftertouch(norm01);
        }
        void onResetControllers() noexcept {
            if (ch)
                chord.reset(ch);
            if (ch > 1)
                return;
            engine.setModWheel(0.0f);
            engine.setAftertouch(0.0f);
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept {
            if (ch)
                chord.panic(ch);
            if (ch <= 1)
                engine.allNotesOff();
        }
    };
    const int member = midiParser_.mpe() ? message.getChannel() : 0;
    midiParser_.process(message, Sink{engine_, fingers_, message.getChannel(), member});
    if (member > 0)
        engine_.setFingers(fingers_);
}

void PluginProcessor::reset() {
    learn_.resetWheel();
    engine_.reset();
    fingers_.clear();
    midiParser_.reset();
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    syncMpe();
    learn_.process(midi, mpe.on());
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    hba::host::takeMidi(midi, [this](const juce::MidiMessage& message) { handleMidi(message); });
    if (channels < 1)
        return;
    // What the engine reports once emptied, as it is when the bypass ends: the target as the controls and the held
    // notes set it, nothing moving towards it.
    TelemetrySnapshot rest = engine_.telemetry();
    rest.active = false;
    rest.expressive = false;
    rest.toneCount = 0;
    rest.arcCount = 0;
    rest.tonalShare = 0.0f;
    rest.echoLevel = 0.0f;
    rest.duckGain = 1.0f;
    rest.inPeakL = rest.inPeakR = rest.outPeakL = rest.outPeakR = 0.0f;
    analysis.pushBypassed(buffer.getReadPointer(0), buffer.getReadPointer(channels - 1), buffer.getNumSamples(), rest);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    if (letGoOfHeld_.exchange(false, std::memory_order_relaxed))
        engine_.letGoOfHeld();
    syncMpe();
    learn_.process(midi, mpe.on());

    const int numSamples = buffer.getNumSamples();
    const int totalChannels = buffer.getNumChannels();
    if (numSamples <= 0 || totalChannels < 1) {
        hba::host::takeMidi(midi, [this](const juce::MidiMessage& message) { handleMidi(message); });
        return;
    }

    const hba::host::MonoInputWidener input(*this, buffer);
    const int mainCh = input.channels();
    if (input.advance(dryDelay_))
        engine_.clearAudio();
    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;

    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());

    const Transport blockStart = readTransport();
    const double quartersPerSample = blockStart.bpm / 60.0 / sampleRate_;
    const int maxChunk = static_cast<int>(std::min({monoScratchR_.size(), inScratchL_.size(), inScratchR_.size()}));
    if (maxChunk <= 0) {
        buffer.clear();
        midi.clear();
        return;
    }

    float grDb = 0.0f, inL = 0.0f, inR = 0.0f, outL = 0.0f, outR = 0.0f;
    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, maxChunk,
        [&](int offset, int count, float* left, float* right) {
            const auto [scL, scR] = input.widen(offset, count, left, right, monoScratchR_);
            std::copy_n(left, count, inScratchL_.data());
            std::copy_n(right, count, inScratchR_.data());
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            engine_.process(params, transport, left, right, count, scL, scR);
            dryDelay_.blend(offset, count, left, right);
            const TelemetrySnapshot& sliceMeters = engine_.telemetry();
            grDb = std::max(grDb, sliceMeters.gainReductionDb);
            inL = std::max(inL, sliceMeters.inPeakL);
            inR = std::max(inR, sliceMeters.inPeakR);
            outL = std::max(outL, sliceMeters.outPeakL);
            outR = std::max(outR, sliceMeters.outPeakR);
            if (isMono) {
                for (int i = 0; i < count; ++i)
                    left[i] = right[i] = 0.5f * (left[i] + right[i]);
            }
            analysis.push(inScratchL_.data(), inScratchR_.data(), left, right, count);
        },
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });
    midi.clear();
    TelemetrySnapshot snapshot = engine_.telemetry();
    snapshot.gainReductionDb = grDb;
    snapshot.inPeakL = inL;
    snapshot.inPeakR = inR;
    snapshot.outPeakL = outL;
    snapshot.outPeakR = outR;
    analysis.setTelemetry(snapshot);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
}

bool PluginProcessor::restoreSession(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return false;
    bool discarded = false;
    for (int i = session.getNumChildren(); --i >= 0;)
        if (const auto child = session.getChild(i);
            child.hasType("PARAM") && state.getParameter(child["id"].toString()) == nullptr) {
            session.removeChild(i, nullptr);
            discarded = true;
        }
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    modulation.reloadFromState();
    // Save only the routes that survived when discarding retired parameters.
    if (discarded)
        modulation.setRoutes(modulation.routes());
    return true;
}

} // namespace cn

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new cn::PluginProcessor(); }
