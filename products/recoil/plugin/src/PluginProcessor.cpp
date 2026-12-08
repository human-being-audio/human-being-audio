// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>

#include <algorithm>

namespace rc {

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "Recoil", makeParameterLayout()),
      curves(state, defaultModCurves(), juce::Identifier("RecoilModCurves"), true), modulation(state),
      presets(state, curves, modulation),
      samples([this](const UserSample& s) { engine_.setUserSample(s); }, [this] { engine_.clearUserSample(); }),
      values_(state) {}

PluginProcessor::~PluginProcessor() = default;

double PluginProcessor::getTailLengthSeconds() const { return engine_.tailSeconds(currentParams(), routes()); }

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    widener_.prepare(samplesPerBlock);
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    const auto scratchSize = static_cast<std::size_t>(std::max(4096, blockSize_));
    monoScratchR_.assign(scratchSize, 0.0f);
    inScratchL_.assign(scratchSize, 0.0f);
    inScratchR_.assign(scratchSize, 0.0f);
    analysis.setSampleRate(sampleRate_);
    cpuLoad.prepare(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    engine_.prepare(sampleRate_, blockSize_);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(modulation.routes());
    samples.republish();
    {
        const juce::ScopedLock scoped(frozenLock_);
        if (pendingFrozenLive_.valid())
            engine_.restoreFrozenLiveSample(pendingFrozenLive_);
    }
    setLatencySamples(engine_.latencySamples());
    analysis.setLatency(engine_.latencySamples());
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
    if (const auto* playHead = getPlayHead()) {
        if (const auto position = playHead->getPosition()) {
            transport.bpm = position->getBpm().orFallback(transport.bpm);
            transport.ppq = position->getPpqPosition().orFallback(0.0);
            transport.playing = position->getIsPlaying();
        }
    }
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
    midiParser_.process(message, Sink{engine_});
}

void PluginProcessor::reset() { engine_.reset(); }

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    (void)widener_.widen(*this, buffer);
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);

    const int numSamples = buffer.getNumSamples();
    const int totalChannels = buffer.getNumChannels();
    if (numSamples <= 0 || totalChannels < 1)
        return;

    const float* scLeft = nullptr;
    const float* scRight = nullptr;
    const int mainCh = std::clamp(widener_.widen(*this, buffer, scLeft, scRight), 1, 2);
    const bool hasSidechain = scLeft != nullptr;
    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;

    const Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (modulation.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);

    const Transport blockStart = readTransport();
    if (blockStart.playing && blockStart.bpm >= 30.0 && blockStart.bpm <= 300.0)
        lastBpm_.store(blockStart.bpm, std::memory_order_relaxed);
    else
        lastBpm_.store(static_cast<double>(params[ParamId::internalBpm]), std::memory_order_relaxed);
    const double quartersPerSample = blockStart.bpm / 60.0 / sampleRate_;
    const int maxChunk =
        static_cast<int>(std::min(monoScratchR_.size(), std::min(inScratchL_.size(), inScratchR_.size())));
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
    auto tree = state.copyState();
    learn_.save(tree);
    samples.appendState(tree);
    if (currentParams().flag(ParamId::freeze)) {
        UserSample frozen;
        if (engine_.copyActiveLiveSample(frozen) && frozen.valid()) {
            SampleStore::appendSampleNode(tree, "RecoilFrozenLive", frozen);
        } else {
            const juce::ScopedLock scoped(frozenLock_);
            if (pendingFrozenLive_.valid())
                SampleStore::appendSampleNode(tree, "RecoilFrozenLive", pendingFrozenLive_);
        }
    }
    if (const auto xml = tree.createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return;
    auto session = juce::ValueTree::fromXml(*xml);
    UserSample restoredSample;
    const bool sampleOk = SampleStore::decodeState(session, restoredSample);
    UserSample restoredFrozen;
    const bool frozenOk = SampleStore::decodeSampleNode(session, "RecoilFrozenLive", restoredFrozen);

    for (const auto& s : kParams) {
        const juce::String id(std::string(s.key));
        if (!session.getChildWithProperty("id", id).isValid()) {
            juce::ValueTree param("PARAM");
            param.setProperty("id", id, nullptr);
            param.setProperty("value", s.def, nullptr);
            session.appendChild(param, nullptr);
        }
    }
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
        if (pendingFrozenLive_.valid())
            engine_.restoreFrozenLiveSample(pendingFrozenLive_);
    }
    bouncer.invalidate();
    history = {};
}

} // namespace rc

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new rc::PluginProcessor(); }
