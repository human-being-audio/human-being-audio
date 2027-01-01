// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>

namespace rc {

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "Hitglide", hba::host::makeParameterLayout(kParams)),
      curves(state, defaultModCurves(), juce::Identifier("HitglideModCurves"), true), modulation(state),
      presets(state, curves, modulation),
      samples([this](const UserSample& s) { engine_.setUserSample(s); }, [this] { engine_.clearUserSample(); }),
      values_(state, kParams) {}

PluginProcessor::~PluginProcessor() = default;

double PluginProcessor::getTailLengthSeconds() const { return engine_.tailSeconds(currentParams(), playedRoutes()); }

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    const auto scratchSize = static_cast<std::size_t>(std::max(4096, blockSize_));
    monoScratchR_.assign(scratchSize, 0.0f);
    analysis.setSampleRate(sampleRate_);
    cpuLoad.prepare(sampleRate_);
    prepareEngine();
}

UserSample PluginProcessor::frozenLive() const {
    if (!currentParams().flag(ParamId::freeze))
        return {};
    UserSample frozen;
    if (engine_.copyActiveLiveSample(frozen) && frozen.valid())
        return frozen;
    const juce::ScopedLock scoped(frozenLock_);
    return pendingFrozenLive_;
}

void PluginProcessor::prepareEngine() {
    UserSample frozen = frozenLive();
    engine_.prepare(sampleRate_, blockSize_);
    dryDelay_.prepare(engine_.latencySamples(), sampleRate_);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(midiLearn().depths.prepared(modulation, audioRoutes_));
    samples.republish();
    {
        const juce::ScopedLock scoped(frozenLock_);
        pendingFrozenLive_ = std::move(frozen);
        if (pendingFrozenLive_.valid())
            engine_.restoreFrozenLiveSample(pendingFrozenLive_);
    }
    setLatencySamples(engine_.latencySamples());
}

bool PluginProcessor::pinLiveCapture() {
    UserSample live;
    if (!engine_.copyActiveLiveSample(live) || !live.valid())
        return false;
    live.name = "Live Capture";
    samples.replace(std::move(live));
    return true;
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
    midiParser_.reset(12.0f);
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    hba::host::takeMidi(midi, [this](const juce::MidiMessage& message) { handleMidi(message); });
    if (channels < 1)
        return;
    // What the engine reports once emptied, as it is when the bypass ends: the captured hits and the dropped sample
    // stay, nothing plays.
    TelemetrySnapshot rest = engine_.telemetry();
    rest.active = false;
    rest.phraseActive = false;
    rest.phraseProgress = 0.0f;
    rest.fusion = 0.0f;
    rest.envLevel = 0.0f;
    rest.detectorEnvDb = TelemetrySnapshot{}.detectorEnvDb;
    rest.outPeakL = rest.outPeakR = 0.0f;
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
    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;
    if (input.advance(dryDelay_))
        engine_.clearAudio();

    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());

    const Transport blockStart = readTransport();
    lastBpm_.store(playedBpm(params, blockStart.playing, blockStart.bpm), std::memory_order_relaxed);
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
            outL = std::max(outL, sliceMeters.outPeakL);
            outR = std::max(outR, sliceMeters.outPeakR);
            if (isMono) {
                for (int i = 0; i < count; ++i)
                    left[i] = right[i] = 0.5f * (left[i] + right[i]);
            }
            analysis.push(nullptr, nullptr, left, right, count);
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
    auto tree = state.copyState();
    samples.appendState(tree);
    if (const UserSample frozen = frozenLive(); frozen.valid())
        SampleStore::appendSampleNode(tree, "HitglideFrozenLive", frozen);
    writeSession(std::move(tree), destination);
}

bool PluginProcessor::restoreSession(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return false;
    UserSample restoredSample;
    const bool sampleOk = SampleStore::decodeState(session, restoredSample);
    UserSample restoredFrozen;
    const bool frozenOk = SampleStore::decodeSampleNode(session, "HitglideFrozenLive", restoredFrozen);

    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    modulation.reloadFromState();
    if (sampleOk && restoredSample.valid())
        samples.replace(std::move(restoredSample));
    else
        samples.clear();
    {
        const juce::ScopedLock scoped(frozenLock_);
        pendingFrozenLive_ = (frozenOk && restoredFrozen.valid()) ? std::move(restoredFrozen) : UserSample{};
        if (pendingFrozenLive_.valid() || currentParams().flag(ParamId::freeze))
            engine_.restoreFrozenLiveSample(pendingFrozenLive_);
    }
    bouncer.invalidate();
    return true;
}

} // namespace rc

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new rc::PluginProcessor(); }
