// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace dt {

namespace {
const juce::String kQualityId{"quality"};
constexpr std::array<int, 3> kOsFactors{4, 8, 16};
} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(hba::host::withSynthAndSidechainBuses(BusesProperties())),
      state(*this, nullptr, "Datum", makeParameterLayout()), values_(state), stateStore(state),
      clickStore([this](const ClickSample& s) { engine_.publishClickSample(s); },
                 [this] { engine_.clearClickSample(); }),
      presets(state, stateStore) {
    for (const auto& s : kParamSpecs)
        state.addParameterListener(std::string(s.key), this);
}

PluginProcessor::~PluginProcessor() {
    for (const auto& s : kParamSpecs)
        state.removeParameterListener(std::string(s.key), this);
    cancelPendingUpdate();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_.store(sampleRate > 8000.0 ? sampleRate : 48000.0, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    cpuLoad.prepare(sampleRate_.load(std::memory_order_relaxed));
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto qIdx =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(engineSampleRate(), blockSize_, kOsFactors[qIdx]);
    audioBundle_ = stateStore.all();
    engine_.setPatch(audioBundle_);
    setLatencySamples(engine_.latencySamples());
}

// Called on whichever thread changed the parameter (automation: the audio thread). The WAV corners are not
// invalidated here: PluginModel makes an export stale once what is set has moved on and held still.
void PluginProcessor::parameterChanged(const juce::String& id, float) {
    if (id == kQualityId) {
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
}

void PluginProcessor::handleAsyncUpdate() {
    if (pendingPrepare_.exchange(false, std::memory_order_acq_rel)) {
        suspendProcessing(true);
        prepareEngine();
        suspendProcessing(false);
    }
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isSynthWithSidechainLayoutSupported(layouts);
}

void PluginProcessor::requestAudition(int slotIndex, float velocity) noexcept {
    pendingAuditionVel_.store(std::clamp(velocity, 0.05f, 1.0f), std::memory_order_relaxed);
    pendingAuditionSlot_.store(std::clamp(slotIndex, -1, kKitSlots - 1), std::memory_order_release);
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
        standalonePpq_ += (transport.bpm / 60.0 / engineSampleRate()) * static_cast<double>(numSamples);
    }
    return transport;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    if (message.isNoteOn()) {
        engine_.triggerMidi(message.getNoteNumber(), message.getFloatVelocity());
    } else if (message.isNoteOff()) {
        engine_.noteOff(message.getNoteNumber());
    } else if (message.isAllNotesOff() || message.isAllSoundOff()) {
        engine_.allNotesOff();
    }
}

// A learned controller moves its parameter while bypassed too; the rest is JUCE's own bypass.
void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    juce::AudioProcessor::processBlockBypassed(buffer, midi);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);

    const int numSamples = buffer.getNumSamples();
    auto outBus = getBusBuffer(buffer, false, 0);
    const int outChannels = outBus.getNumChannels();
    if (numSamples <= 0 || outChannels < 1) {
        buffer.clear();
        midi.clear();
        return;
    }

    // Safely snapshot optional sidechain input BEFORE writing synth output
    // (JUCE may alias input & output bus channel pointers in-place).
    const float* scInL = nullptr;
    const float* scInR = nullptr;
    const bool hasSc = hba::host::getSidechainPointers(*this, buffer, scInL, scInR);

    const Params params = values_.snapshot();
    if (stateStore.pull(audioBundle_))
        engine_.setPatch(audioBundle_);

    const int audSlot = pendingAuditionSlot_.exchange(-2, std::memory_order_acq_rel);
    if (audSlot >= -1) {
        const int target = audSlot < 0 ? params.choice(ParamId::activeSlot) : audSlot;
        engine_.triggerSlot(target, pendingAuditionVel_.load(std::memory_order_relaxed));
    }

    for (int ch = 2; ch < outChannels; ++ch)
        outBus.clear(ch, 0, numSamples);

    const Transport transportStart = readTransport(numSamples);
    lastBpm_.store(transportStart.bpm, std::memory_order_relaxed);
    const double beatsPerSample = (transportStart.bpm / 60.0) / engineSampleRate();

    hba::host::renderMidiBlock(
        outBus, midi, monoScratchR_, hasSc ? static_cast<int>(scScratchL_.size()) : numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(offset) * beatsPerSample;
            if (hasSc) {
                std::copy_n(scInL + offset, count, scScratchL_.data());
                std::copy_n(scInR + offset, count, scScratchR_.data());
            }
            engine_.process(params, seg, left, right, count, hasSc ? scScratchL_.data() : nullptr,
                            hasSc ? scScratchR_.data() : nullptr);
        },
        [&](const juce::MidiMessage& message) { handleMidi(message); });

    midi.clear();
    telemetry.publish(engine_.telemetry());
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto session = state.copyState();
    clickStore.appendState(session);
    learn_.save(session);
    if (const auto xml = session.createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return;
    auto session = juce::ValueTree::fromXml(*xml);
    // A Datum 1.x session carries its parameters to 2.0's meaning first, and every parameter the session
    // does not have starts from its default (not from what this instance had).
    StateStore::migrateLegacySession(session);
    for (const auto& s : kParamSpecs) {
        const juce::String key(std::string(s.key));
        bool found = false;
        for (int i = 0; i < session.getNumChildren() && !found; ++i)
            found = session.getChild(i).hasType("PARAM") && session.getChild(i).getProperty("id").toString() == key;
        if (!found) {
            juce::ValueTree node("PARAM");
            node.setProperty("id", key, nullptr);
            node.setProperty("value", s.def, nullptr);
            session.appendChild(node, nullptr);
        }
    }
    ClickSample sample;
    // A malformed click child only loses the click: the parameters, curves and pattern still restore.
    ClickStore::decodeState(session, sample);
    state.replaceState(session);
    learn_.restore(session);
    clickStore.replace(std::move(sample));
    stateStore.reloadFromState();
    presets.reloadFromState();
    history = {};
}

} // namespace dt

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new dt::PluginProcessor(); }
