// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <bit>

namespace co {

namespace {
const juce::String kQualityId{"quality"};
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "OrbitTension", hba::host::makeParameterLayout(kParams)),
      curves(state, defaultModCurves(), juce::Identifier("OrbitTensionModCurves"), true), modulation(state),
      presets(state, curves, modulation), values_(state, kParams) {
    state.addParameterListener(kQualityId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    stopUpdates();
}

double PluginProcessor::getTailLengthSeconds() const {
    TailKey key;
    key.prepared = prepared_.load(std::memory_order_acquire);
    key.routes = modulation.revision();
    key.depths = heldDepths();
    key.bpm = std::bit_cast<std::uint64_t>(engine_.lastBpm());
    const Params params = values_.snapshot();
    for (std::size_t i = 0; i < key.params.size(); ++i)
        key.params[i] = std::bit_cast<std::uint32_t>(params[Engine::kTailParams[i]]);
    return tail_.get(key, [&] { return engine_.tailSeconds(params, playedRoutes(key.depths)); });
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    cpuLoad.prepare(sampleRate_);
    const auto scratchSize = static_cast<std::size_t>(std::max(4096, blockSize_));
    monoScratchR_.assign(scratchSize, 0.0f);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto quality =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(sampleRate_, blockSize_, kQualityFactors[quality]);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(midiLearn().depths.prepared(modulation, audioRoutes_));
    dryDelay_.prepare(engine_.latencySamples(), sampleRate_);
    setLatencySamples(engine_.latencySamples());
    prepared_.fetch_add(1, std::memory_order_release);
}

void PluginProcessor::parameterChanged(const juce::String&, float) {
    if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating()) {
        if (mm->isThisTheMessageThread())
            handleAsyncUpdate();
        else
            triggerAsyncUpdate();
    } else {
        handleAsyncUpdate();
    }
}

void PluginProcessor::handleAsyncUpdate() {
    suspendProcessing(true);
    prepareEngine();
    suspendProcessing(false);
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
        int channel;
        void onNoteOn(int note, float) noexcept { engine.noteOn(note, channel); }
        void onNoteOff(int note) noexcept { engine.noteOff(note, channel); }
        void onPitchBend(float semitones) noexcept { engine.pitchBend(semitones); }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool) noexcept {}
        void onTimbre(float norm01) noexcept { engine.setTimbre(norm01); }
        void onChannelPressure(float norm01) noexcept { engine.setAftertouch(norm01); }
        void onPolyAftertouch(int, float norm01) noexcept { engine.setAftertouch(norm01); }
        void onResetControllers() noexcept {
            engine.setModWheel(0.0f);
            engine.setTimbre(0.5f);
            engine.setAftertouch(0.0f);
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };
    midiParser_.process(message, Sink{engine_, message.getChannel()});
}

void PluginProcessor::reset() {
    learn_.resetWheel();
    engine_.reset();
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    hba::host::takeMidi(midi, [this](const juce::MidiMessage& message) { handleMidi(message); });
    if (channels < 1)
        return;
    TelemetrySnapshot rest{};
    rest.sampleRate = static_cast<float>(sampleRate_);
    rest.bpm = engine_.telemetry().bpm;
    analysis.pushBypassed(buffer.getReadPointer(0), buffer.getReadPointer(channels - 1), buffer.getNumSamples(), rest);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);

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
    const int maxChunk = static_cast<int>(monoScratchR_.size());
    if (maxChunk <= 0) {
        buffer.clear();
        midi.clear();
        return;
    }

    float grDb = 0.0f, outL = 0.0f, outR = 0.0f;
    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, maxChunk,
        [&](int offset, int count, float* left, float* right) {
            const auto [scL, scR] = input.widen(offset, count, left, right, monoScratchR_);
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            engine_.process(params, transport, left, right, count, scL, scR);
            dryDelay_.blend(offset, count, left, right);
            const TelemetrySnapshot& sliceMeters = engine_.telemetry();
            grDb = std::max(grDb, sliceMeters.gainReductionDb);
            if (isMono) {
                float monoPeak = 0.0f;
                for (int i = 0; i < count; ++i) {
                    const float m = 0.5f * (left[i] + right[i]);
                    left[i] = right[i] = m;
                    monoPeak = std::max(monoPeak, std::abs(m));
                }
                outL = std::max(outL, monoPeak);
                outR = std::max(outR, monoPeak);
            } else {
                outL = std::max(outL, sliceMeters.outPeakL);
                outR = std::max(outR, sliceMeters.outPeakR);
            }
        },
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });
    midi.clear();
    TelemetrySnapshot snapshot = engine_.telemetry();
    snapshot.gainReductionDb = grDb;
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
    state.replaceState(session);
    learn_.restore(state.state);
    curves.reloadFromState();
    modulation.reloadFromState();
    return true;
}

} // namespace co

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new co::PluginProcessor(); }
