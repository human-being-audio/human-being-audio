// SPDX-License-Identifier: AGPL-3.0-or-later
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
      state(*this, nullptr, "Continuum", hba::host::makeParameterLayout(kParams)),
      curves(state, defaultModCurves(), juce::Identifier("ContinuumModCurves"), true), modulation(state),
      presets(state, curves, modulation), values_(state, kParams) {}

PluginProcessor::~PluginProcessor() = default;

double PluginProcessor::getTailLengthSeconds() const { return engine_.tailSeconds(currentParams(), routes()); }

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    widener_.prepare(samplesPerBlock);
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
    engine_.setModCurves(curves.all());
    engine_.setRoutes(modulation.routes());
    dryDelay_.prepare(engine_.latencySamples());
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

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        void onNoteOn(int note, float) noexcept { engine.noteOn(note); }
        void onNoteOff(int note) noexcept { engine.noteOff(note); }
        void onPitchBend(float semitones) noexcept { engine.pitchBend(semitones); }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool) noexcept {}
        void onTimbre(float) noexcept {}
        void onChannelPressure(float norm01) noexcept { engine.setAftertouch(norm01); }
        void onPolyAftertouch(int, float norm01) noexcept { engine.setAftertouch(norm01); }
        void onResetControllers() noexcept {
            engine.setModWheel(0.0f);
            engine.setAftertouch(0.0f);
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };
    midiParser_.process(message, Sink{engine_});
}

void PluginProcessor::reset() {
    engine_.reset();
    dryDelay_.reset();
    wasBypassed_ = false;
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    wasBypassed_ = true;
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    const int channels = widener_.widen(*this, buffer);
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    if (wasBypassed_) {
        engine_.clearAudio();
        wasBypassed_ = false;
    }
    if (letGoOfHeld_.exchange(false, std::memory_order_relaxed))
        engine_.letGoOfHeld();
    learn_.process(midi);

    const int numSamples = buffer.getNumSamples();
    const int totalChannels = buffer.getNumChannels();
    if (numSamples <= 0 || totalChannels < 1)
        return;

    const float* scLeft = nullptr;
    const float* scRight = nullptr;
    const int mainCh = std::clamp(widener_.widen(*this, buffer, scLeft, scRight), 1, 2);
    const bool hasSidechain = scLeft != nullptr;
    dryDelay_.advance(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;

    const Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (modulation.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);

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
            if (isMono)
                std::copy_n(left, count, right);
            std::copy_n(left, count, inScratchL_.data());
            std::copy_n(right, count, inScratchR_.data());
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            engine_.process(params, transport, left, right, count, hasSidechain ? scLeft + offset : nullptr,
                            hasSidechain ? scRight + offset : nullptr);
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
        [&](const juce::MidiMessage& message) { handleMidi(message); });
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

void PluginProcessor::setStateInformation(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return;
    // A 1.x session carries 1.x's engine choice, a parameter 2.0 retired. Its Feedback was Bloom, a sound 2.0 no
    // longer makes: it opens at Init's Feedback with no route to it, rather than as an echo loop it never set.
    const bool fromOne = session.getChildWithProperty("id", "engineMode").isValid();
    const auto& feedback = spec(ParamId::feedback);
    if (fromOne)
        if (auto param = session.getChildWithProperty("id", juce::String(std::string(feedback.key))); param.isValid())
            param.setProperty("value", feedback.def, nullptr);
    // The retired parameters go with it, so a 1.x session saved again from 2.0 is a 2.0 session and its Feedback
    // stays as the player set it.
    for (int i = session.getNumChildren(); --i >= 0;)
        if (const auto child = session.getChild(i);
            child.hasType("PARAM") && state.getParameter(child["id"].toString()) == nullptr)
            session.removeChild(i, nullptr);
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    modulation.reloadFromState();
    if (fromOne) {
        auto kept = modulation.routes();
        for (auto& route : kept)
            if (route.source != ModSource::off && Matrix::destInfo(route.dest).param == ParamId::feedback)
                route = {};
        modulation.setRoutes(kept);
    }
    history = {};
}

} // namespace cn

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new cn::PluginProcessor(); }
