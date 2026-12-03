// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/sidechain.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace pv {

namespace {
const juce::String kQualityId{"quality"};
const juce::String kLatencyId{"latencyMode"};
} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "PrismVein", makeParameterLayout()),
      curves(state, defaultModCurves(), juce::Identifier("PrismVeinModCurves"), true), chords(state), modulation(state),
      presets(state, curves, chords, modulation), values_(state) {
    state.state.setProperty(kStateVersionId, kStateVersion, nullptr);
    state.addParameterListener(kQualityId, this);
    state.addParameterListener(kLatencyId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    state.removeParameterListener(kLatencyId, this);
    cancelPendingUpdate();
}

double PluginProcessor::getTailLengthSeconds() const {
    const Params params = currentParams();
    if (params.flag(ParamId::freeze))
        return std::numeric_limits<double>::infinity();
    double decayMs = static_cast<double>(params[ParamId::decay]);
    if (const auto dest = modDestFor(ParamId::decay)) {
        const auto [low, high] = hba::core::modSumBounds(routes(), *dest, kModSources);
        (void)low;
        decayMs = hba::core::applyModulation(modDestInfo(*dest), decayMs, std::max(0.0, high));
    }
    return decayMs * 0.001 + static_cast<double>(engine_.latencySamples()) / sampleRate_;
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate > 8000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    midiParser_.reset(2.0f);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const Params params = values_.snapshot();
    engine_.setParams(params);
    engine_.prepare(sampleRate_, blockSize_, qualityFactor(params));
    audioCurves_ = curves.all();
    audioRoutes_ = modulation.routes();
    audioChords_ = chords.get();
    engine_.setCurves(audioCurves_);
    engine_.setRoutes(audioRoutes_);
    engine_.setChords(audioChords_);
    for (auto& delay : dryDelay_)
        delay.prepare(engine_.latencySamples());
    setLatencySamples(engine_.latencySamples());
}

void PluginProcessor::schedulePrepare() {
    pendingPrepare_.store(true, std::memory_order_release);
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating()) {
        if (mm->isThisTheMessageThread())
            handleAsyncUpdate();
        else
            triggerAsyncUpdate();
    } else {
        handleAsyncUpdate();
    }
}

void PluginProcessor::parameterChanged(const juce::String& id, float) {
    if (id == kQualityId || id == kLatencyId)
        schedulePrepare();
}

void PluginProcessor::handleAsyncUpdate() {
    if (pendingPrepare_.exchange(false, std::memory_order_acq_rel)) {
        suspendProcessing(true);
        prepareEngine();
        suspendProcessing(false);
    }
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    if (in != juce::AudioChannelSet::stereo() && in != juce::AudioChannelSet::mono())
        return false;
    if (layouts.inputBuses.size() > 1) {
        const auto& sc = layouts.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

Transport PluginProcessor::readTransport(int numSamples) {
    Transport transport;
    if (const auto* playHead = getPlayHead()) {
        if (const auto position = playHead->getPosition()) {
            transport.bpm = position->getBpm().orFallback(transport.bpm);
            transport.ppq = position->getPpqPosition().orFallback(0.0);
            transport.playing = position->getIsPlaying();
            return transport;
        }
    }
    if (wrapperType == wrapperType_Standalone) {
        transport.bpm = 172.0;
        transport.ppq = standalonePpq_;
        transport.playing = true;
        standalonePpq_ += (transport.bpm / 60.0 / sampleRate_) * static_cast<double>(numSamples);
    }
    return transport;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        void onNoteOn(int note, float vel) noexcept { engine.noteOn(note, vel); }
        void onNoteOff(int note) noexcept { engine.noteOff(note); }
        void onPitchBend(float semitones) noexcept { engine.setPitchBend(semitones); }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool down) noexcept { engine.setSustainPedal(down); }
        void onTimbre(float) noexcept {}
        void onChannelPressure(float value) noexcept { engine.setPressure(value); }
        void onPolyAftertouch(int, float value) noexcept { engine.setPressure(value); }
        void onResetControllers() noexcept { engine.resetControllers(); }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };
    midiParser_.process(message, Sink{engine_});
}

// Keeps a latency-aligned dry copy so the host's bypass stays in time with the processed path.
void PluginProcessor::advanceDryDelay(juce::AudioBuffer<float>& buffer, bool bypassed) {
    const int channels =
        std::min({getMainBusNumInputChannels(), buffer.getNumChannels(), static_cast<int>(dryDelay_.size())});
    for (int ch = 0; ch < channels; ++ch) {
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
    advanceDryDelay(buffer, true);
    bypassed_ = true;
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int totalChannels = buffer.getNumChannels();
    if (numSamples <= 0 || totalChannels < 1) {
        midi.clear();
        return;
    }
    advanceDryDelay(buffer, false);
    if (bypassed_) { // back from bypass: what the engine held (rings, delays, the STFT) is from before it
        engine_.reset();
        bypassed_ = false;
    }

    const int mainCh = std::min(totalChannels, std::max(1, getChannelCountOfBus(true, 0)));
    const bool isMono = mainCh == 1;
    // The optional sidechain (input bus 1). Its channels sit beyond the main bus's, so the in-place render below
    // never overwrites them.
    const float* scBusL = nullptr;
    const float* scBusR = nullptr;
    const bool hasSc = hba::host::getSidechainPointers(*this, buffer, scBusL, scBusR, 1);

    engine_.setParams(values_.snapshot());
    if (curves.pull(audioCurves_))
        engine_.setCurves(audioCurves_);
    if (modulation.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    if (chords.pull(audioChords_))
        engine_.setChords(audioChords_);

    const Transport transportStart = readTransport(numSamples);
    const double beatsPerSample = (transportStart.bpm / 60.0) / sampleRate_;

    // The meters gather across the engine's slices (MIDI events split the block).
    float inPeakL = 0.0f, inPeakR = 0.0f, peakL = 0.0f, peakR = 0.0f, gr = 0.0f;
    bool sounding = false;
    const auto render = [&](int from, int to) {
        int pos = from;
        while (pos < to) {
            const int chunk = std::min(kMaxRenderFrames, to - pos);
            float* left = buffer.getWritePointer(0) + pos;
            float* right = isMono ? monoScratchR_.data() : (buffer.getWritePointer(1) + pos);
            if (isMono)
                std::memcpy(right, left, static_cast<std::size_t>(chunk) * sizeof(float));
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(pos) * beatsPerSample;
            engine_.setTransport(seg);
            engine_.process(left, right, hasSc ? scBusL + pos : nullptr, hasSc ? scBusR + pos : nullptr, left, right,
                            chunk);
            if (isMono)
                for (int i = 0; i < chunk; ++i)
                    left[i] = 0.5f * (left[i] + right[i]);
            const auto& t = engine_.telemetry();
            inPeakL = std::max(inPeakL, t.inPeakL);
            inPeakR = std::max(inPeakR, t.inPeakR);
            peakL = std::max(peakL, t.peakL);
            peakR = std::max(peakR, t.peakR);
            gr = std::max(gr, t.gainReductionDb);
            sounding = sounding || t.sounding;
            pos += chunk;
        }
    };

    int cursor = 0;
    for (const auto metadata : midi) {
        if (metadata.numBytes > 3)
            continue;
        const int eventSample = std::clamp(metadata.samplePosition, cursor, numSamples);
        render(cursor, eventSample);
        cursor = eventSample;
        handleMidi(metadata.getMessage());
    }
    render(cursor, numSamples);

    const int outCh = getChannelCountOfBus(false, 0);
    for (int ch = mainCh; ch < std::min(outCh, totalChannels); ++ch)
        buffer.clear(ch, 0, numSamples);
    midi.clear();

    TelemetrySnapshot published = engine_.telemetry();
    published.inPeakL = inPeakL;
    published.inPeakR = inPeakR;
    published.peakL = peakL;
    published.peakR = peakR;
    published.gainReductionDb = gr;
    published.sounding = sounding;
    telemetry.publish(published);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    if (const auto xml = state.copyState().createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return;
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names, a
    // curve, the chords) reads as a new instance has it, not as this instance last held it. A session from Prism Vein
    // 1 (no version) loads as the defaults whole: its engines are not these, and a parameter that kept its name
    // (Decay, Tilt, Grit's shaper) no longer means what it meant.
    auto session = juce::ValueTree::fromXml(*xml);
    if (static_cast<int>(session.getProperty(kStateVersionId, 0)) < kStateVersion)
        session = juce::ValueTree(state.state.getType());
    session.setProperty(kStateVersionId, kStateVersion, nullptr);
    for (const auto& spec : kParamSpecs) {
        const juce::String id(std::string(spec.key));
        if (!session.getChildWithProperty("id", id).isValid()) {
            juce::ValueTree param("PARAM");
            param.setProperty("id", id, nullptr);
            param.setProperty("value", spec.def, nullptr);
            session.appendChild(param, nullptr);
        }
    }
    state.replaceState(session);
    curves.reloadFromState();
    chords.reloadFromState();
    modulation.reloadFromState();
    presets.reloadFromState();
    history = {}; // undo and A/B belong to the session that was replaced
    schedulePrepare();
}

} // namespace pv

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new pv::PluginProcessor(); }
