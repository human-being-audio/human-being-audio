// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>

#include <algorithm>

namespace dp {

namespace {
const juce::String kQualityId{"quality"};
}

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "Diptych", makeParameterLayout()),
      curves(state, defaultModCurves(), juce::Identifier("DiptychModCurves"), true), modulation(state),
      presets(state, curves, modulation), values_(state) {
    state.addParameterListener(kQualityId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    cancelPendingUpdate();
}

double PluginProcessor::getTailLengthSeconds() const {
    return engine_.tailSeconds(values_.snapshot(), modulation.routes());
}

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
    const auto quality =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(sampleRate_, blockSize_, kQualityFactors[quality]);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(modulation.routes());
    for (auto& delay : dryDelay_)
        delay.prepare(engine_.latencySamples());
    setLatencySamples(engine_.latencySamples());
    analysis.setLatency(engine_.latencySamples());
}

void PluginProcessor::parameterChanged(const juce::String&, float) {
    if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        mm != nullptr && mm->isThisTheMessageThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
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
    if (const auto* playHead = getPlayHead()) {
        if (const auto position = playHead->getPosition()) {
            const double bpm = position->getBpm().orFallback(transport.bpm);
            const double ppq = position->getPpqPosition().orFallback(0.0);
            transport.bpm = std::isfinite(bpm) ? std::clamp(bpm, 20.0, 400.0) : transport.bpm;
            transport.ppq = std::isfinite(ppq) ? ppq : 0.0;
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

void PluginProcessor::reset() {
    engine_.reset();
    for (auto& delay : dryDelay_)
        delay.clear();
    wasBypassed_ = false;
}

void PluginProcessor::advanceDryDelay(juce::AudioBuffer<float>& buffer, int channels, bool bypassed) {
    for (int ch = 0; ch < std::min(channels, 2); ++ch) {
        auto& delay = dryDelay_[static_cast<std::size_t>(ch)];
        auto* data = buffer.getWritePointer(ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i) {
            const float dry = delay.process(data[i]);
            if (bypassed)
                data[i] = dry;
        }
    }
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    wasBypassed_ = true;
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    advanceDryDelay(buffer, widener_.widen(*this, buffer), true);
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
    TelemetrySnapshot idle{};
    idle.sampleRate = static_cast<float>(sampleRate_);
    idle.oversampling = engine_.oversamplingFactor();
    analysis.setTelemetry(idle);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    if (wasBypassed_) {
        engine_.reset();
        wasBypassed_ = false;
    }
    learn_.process(midi);

    const int numSamples = buffer.getNumSamples();
    const int totalChannels = buffer.getNumChannels();
    if (numSamples <= 0 || totalChannels < 1)
        return;

    const float* scLeft = nullptr;
    const float* scRight = nullptr;
    // The main bus alone (a stereo sidechain must never be mistaken for the right channel of a mono track); a mono
    // track on a stereo output plays on both sides.
    const int mainCh = std::clamp(widener_.widen(*this, buffer, scLeft, scRight), 1, 2);
    const bool hasSidechain = scLeft != nullptr;
    advanceDryDelay(buffer, mainCh, false);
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

    // The engine meters each slice it is given; the block's meters are the loudest of its slices.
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
                // Fold to mono here so the analysis sees the mono output; renderMidiBlock's own
                // 0.5 * (L + R) fold of two equal channels then leaves it unchanged.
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
    if (const auto xml = tree.createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return;
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names,
    // a curve) reads as its default, not as this instance last held it (nor as the preset a new instance opens on).
    auto session = juce::ValueTree::fromXml(*xml);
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
    history = {}; // undo and A/B belong to the session that was replaced
}

} // namespace dp

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new dp::PluginProcessor(); }
