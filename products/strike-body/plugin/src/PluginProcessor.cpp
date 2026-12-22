// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include "sb/preset.h"

#include <hba/core/preset_json.h>
#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>

namespace sb {

namespace {
const juce::String kQualityId{"quality"};

// A Strike Body 1.x session (only 1.x had the built-in macroPunch, and its sessions keep every parameter) holds
// its values in 1.x's units: percentages 0..100, decays as time constants, the drop's old curve. They are carried
// to today's parameters the way a 1.x preset is (parsePresetJson), so the session sounds as it did; Quality and
// Bypass stay as the session had them.
void migrateLegacySession(juce::ValueTree& session) {
    if (!session.getChildWithProperty("id", "macroPunch").isValid())
        return;
    auto params = hba::core::Json::object();
    for (const auto& child : session) {
        if (!child.hasType("PARAM"))
            continue;
        const auto value = static_cast<double>(child.getProperty("value"));
        if (std::isfinite(value))
            params[child.getProperty("id").toString().toStdString()] = value;
    }
    auto root = hba::core::Json::object();
    root["params"] = std::move(params);
    const auto legacy = parsePresetJson(root.dump());
    if (!legacy)
        return;
    for (const auto& s : kParams) {
        if (s.id == ParamId::quality || s.id == ParamId::bypass)
            continue;
        const juce::String id(std::string(s.key));
        auto param = session.getChildWithProperty("id", id);
        if (!param.isValid()) {
            param = juce::ValueTree("PARAM");
            param.setProperty("id", id, nullptr);
            session.appendChild(param, nullptr);
        }
        param.setProperty("value", legacy->params.real(s.id), nullptr);
    }
    for (const char* gone : {"macroPunch", "macroTight", "macroMetal", "macroSmack"})
        session.removeChild(session.getChildWithProperty("id", gone), nullptr);
}
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "StrikeBody", hba::host::makeParameterLayout(kParams)), curves(state, defaultModCurves()),
      matrix(state), presets(state, curves, matrix), values_(state, kParams) {
    state.addParameterListener(kQualityId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    stopUpdates();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
    sampleRate_.store(sampleRate > 8000.0 ? sampleRate : 48000.0, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    cpuLoad.prepare(sampleRate_.load(std::memory_order_relaxed));
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto qualityIdx =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(sampleRate_.load(std::memory_order_relaxed), blockSize_, kQualityFactors[qualityIdx]);
    setLatencySamples(engine_.latencySamples());
}

// Called on whichever thread changed the parameter (automation: the audio thread). The bounce is not invalidated
// here: PluginModel makes it stale once what is set has moved on and held still.
void PluginProcessor::parameterChanged(const juce::String& id, float) {
    if (id == kQualityId) {
        const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        if (mm == nullptr || mm->isThisTheMessageThread())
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
    hba::host::readHostTransport(getPlayHead(), transport);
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
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels < 1) {
        buffer.clear();
        midi.clear();
        return;
    }

    Params params = values_.snapshot();
    if (midiLearn().depths.pull(matrix, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());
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
        [&](const juce::MidiMessage& message) {
            wheel.consume(message);
            if (message.isControllerOfType(1) || message.isControllerOfType(121))
                engine_.setModWheel(wheel.patch());
            else
                handleMidi(message, params);
        });

    midi.clear();
    if (engine_.telemetry().triggerCount > 0u)
        telemetry.publish(engine_.telemetry());
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names,
    // a curve) reads as a new instance has it, not as this instance last held it. A 1.x session is converted first.
    auto session = readSession(data, size);
    if (!session.isValid())
        return;
    migrateLegacySession(session);
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    matrix.reloadFromState();
    bouncer.invalidate();
    history = {};
}

} // namespace sb

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new sb::PluginProcessor(); }
