// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace sb {

namespace {
const juce::String kQualityId{"quality"};
} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "StrikeBody", makeParameterLayout()), curves(state, defaultModCurves()), matrix(state),
      presets(state, curves, matrix), values_(state) {
    for (const auto& s : paramSpecs())
        state.addParameterListener(std::string(s.key), this);
    seedPreviewTelemetry();
}

PluginProcessor::~PluginProcessor() {
    for (const auto& s : paramSpecs())
        state.removeParameterListener(std::string(s.key), this);
    cancelPendingUpdate();
}

void PluginProcessor::seedPreviewTelemetry() {
    const Params params = values_.snapshot();
    const double curSr = sampleRate_.load(std::memory_order_relaxed);
    const double sr = curSr > 8000.0 ? curSr : 48000.0;
    auto preview = std::make_unique<Engine>();
    preview->prepare(sr, 256, 2);
    preview->setRoutes(matrix.routes());
    preview->setCurves(curves.all());
    std::array<float, 256> l{};
    std::array<float, 256> r{};
    preview->process(params, l.data(), r.data(), 0);
    preview->trigger(Articulation::main, 1.0f, 1.0f);
    // Render 45 ms silently off the audio thread so the 40 ms Transient Microscope is alive on open.
    const int blocks = std::max(1, static_cast<int>(std::ceil(0.045 * sr / 256.0)));
    for (int b = 0; b < blocks; ++b)
        preview->process(params, l.data(), r.data(), 256);
    telemetry.publish(preview->telemetry());
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_.store(sampleRate > 8000.0 ? sampleRate : 48000.0, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto qualityIdx = static_cast<std::size_t>(
        std::clamp(values_.snapshot().choice(ParamId::quality), 0, static_cast<int>(kQualityFactors.size()) - 1));
    engine_.prepare(sampleRate_.load(std::memory_order_relaxed), blockSize_, kQualityFactors[qualityIdx]);
    setLatencySamples(engine_.latencySamples());
}

void PluginProcessor::parameterChanged(const juce::String& id, float) {
    bouncer.invalidate();
    if (id == kQualityId) {
        if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
            mm != nullptr && mm->isThisTheMessageThread())
            handleAsyncUpdate();
        else
            triggerAsyncUpdate();
    }
}

void PluginProcessor::handleAsyncUpdate() {
    suspendProcessing(true);
    prepareEngine();
    suspendProcessing(false);
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (!layouts.getMainInputChannelSet().isDisabled())
        return false;
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void PluginProcessor::triggerAudition(Articulation art, float velocity) noexcept {
    const std::uint32_t w = audWrite_.load(std::memory_order_relaxed);
    const std::uint32_t r = audRead_.load(std::memory_order_acquire);
    if (w - r >= static_cast<std::uint32_t>(kAuditionQueueSize))
        return;
    const auto velByte =
        static_cast<std::uint32_t>(std::clamp(static_cast<int>(std::lround(velocity * 255.0f)), 1, 255));
    const std::uint32_t packed = (static_cast<std::uint32_t>(art) & 0x3u) | (velByte << 8u);
    audQueue_[w & kAuditionQueueMask] = packed;
    audWrite_.store(w + 1u, std::memory_order_release);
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

void PluginProcessor::setRoutes(const ModRoutes& routes) {
    matrix.setRoutes(routes);
    bouncer.invalidate();
}

void PluginProcessor::setModCurves(const ModCurves& next) {
    curves.setAll(next);
    bouncer.invalidate();
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message, const Params& params) noexcept {
    if (message.isNoteOn()) {
        engine_.noteOn(message.getNoteNumber(), message.getFloatVelocity(), params);
    } else if (message.isNoteOff()) {
        engine_.noteOff(message.getNoteNumber());
    } else if (message.isAllNotesOff() || message.isAllSoundOff()) {
        engine_.allNotesOff();
    }
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels < 1) {
        buffer.clear();
        midi.clear();
        return;
    }

    const Params params = values_.snapshot();
    if (matrix.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    if (curves.pull(audioCurves_))
        engine_.setCurves(audioCurves_);
    const Transport blockStart = readTransport();
    const double quartersPerSample = blockStart.bpm / 60.0 / sampleRate_.load(std::memory_order_relaxed);

    // Drain UI audition pad / Chladni tap triggers lock-free with up-to-date cached params.
    std::uint32_t r = audRead_.load(std::memory_order_relaxed);
    const std::uint32_t w = audWrite_.load(std::memory_order_acquire);
    if (r != w) {
        engine_.process(params, blockStart, buffer.getWritePointer(0), monoScratchR_.data(), 0);
        while (r != w) {
            const std::uint32_t packed = audQueue_[r & kAuditionQueueMask];
            const auto art = static_cast<Articulation>(packed & 0x3u);
            const float vel = static_cast<float>((packed >> 8u) & 0xffu) / 255.0f;
            engine_.trigger(art, vel, 1.0f);
            ++r;
        }
        audRead_.store(r, std::memory_order_release);
    }

    // Sample-accurate incoming MIDI processing (skip SysEx to prevent audio-thread heap allocations).
    hba::host::renderMidiBlock(
        buffer, midi, monoScratchR_, numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            engine_.process(params, transport, left, right, count);
        },
        [&](const juce::MidiMessage& message) { handleMidi(message, params); });

    midi.clear();
    if (engine_.telemetry().triggerCount > 0u)
        telemetry.publish(engine_.telemetry());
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
    state.replaceState(juce::ValueTree::fromXml(*xml));
    curves.reloadFromState();
    matrix.reloadFromState();
    presets.reloadFromState();
    history = {};
    seedPreviewTelemetry();
}

} // namespace sb

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new sb::PluginProcessor(); }
