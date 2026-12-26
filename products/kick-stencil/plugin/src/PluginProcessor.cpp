// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <string_view>

namespace dt {

namespace {
const juce::String kQualityId{"quality"};
const juce::Identifier kRoutesProp{RouteCodec::routesProperty};
const juce::Identifier kCurvesProp{"KickStencilModCurvesJson"};
const juce::Identifier kParamType{"PARAM"};
const juce::Identifier kIdProp{"id"};
const juce::Identifier kValueProp{"value"};

juce::ValueTree findParamNode(juce::ValueTree& session, std::string_view key) {
    for (int i = 0; i < session.getNumChildren(); ++i) {
        auto child = session.getChild(i);
        if (child.hasType(kParamType) && child.getProperty(kIdProp).toString() == juce::String(std::string(key)))
            return child;
    }
    return {};
}

// Before a session's tree replaces the parameters: a Kick Stencil 1.x session (no routes) has its parameters carried
// to 2.0's meaning (Vel Punch as the Velocity route on Force, the full-velocity tones, the decays as times to
// -60 dB) and its routes written.
void migrateLegacySession(juce::ValueTree& session) {
    if (session.hasProperty(kRoutesProp))
        return;
    const auto carry = [&session](std::string_view key, float lo, float hi, float scale) {
        auto node = findParamNode(session, key);
        if (!node.isValid())
            return;
        const float old = static_cast<float>(node.getProperty(kValueProp));
        if (!std::isfinite(old))
            return;
        const auto id = findParam(key);
        node.setProperty(kValueProp, clampValue(spec(*id), std::clamp(old, lo, hi) * scale), nullptr);
    };
    carry("beaterTone", 250.0f, 12000.0f, legacy::kBeaterFullVelocity);
    carry("noiseHz", 400.0f, 14000.0f, legacy::kNoiseFullVelocity);
    carry("fmDecayMs", 2.0f, 65.0f, legacy::kDecayToT60);
    carry("noiseDecayMs", 3.0f, 120.0f, legacy::kDecayToT60);
    float velToPunch = kDefaultVelToPunch;
    if (auto node = findParamNode(session, "velToPunch"); node.isValid()) {
        const float v = static_cast<float>(node.getProperty(kValueProp));
        if (std::isfinite(v))
            velToPunch = std::clamp(v, 0.0f, 1.0f);
        session.removeChild(node, nullptr);
    }
    session.setProperty(kRoutesProp, juce::String(serializeRoutes(defaultRoutes(velToPunch))), nullptr);
}
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(hba::host::withSynthAndSidechainBuses(BusesProperties())),
      state(*this, nullptr, "KickStencil", hba::host::makeParameterLayout(kParamSpecs)), values_(state, kParamSpecs),
      curves(state, defaultModCurves(), CurveStore::Packed{kCurvesProp, &serializeModCurves, &parseModCurves}, true),
      modulation(state), kick(state), clickStore([this](const ClickSample& s) { engine_.publishClickSample(s); },
                                                 [this] { engine_.clearClickSample(); }),
      presets(state, curves, modulation, kick) {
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
    standaloneClock_.reset();
    cpuLoad.prepare(sampleRate_.load(std::memory_order_relaxed));
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto qIdx =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(engineSampleRate(), blockSize_, kQualityFactors[qIdx]);
    audioKick_ = kick.get();
    midiLearn().depths.prepared(modulation, audioRoutes_);
    audioCurves_ = curves.all();
    engine_.setPatch({audioKick_.pitchCurve, audioKick_.ampCurve, audioKick_.pattern, audioRoutes_, audioCurves_});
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

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    if (message.isNoteOn()) {
        engine_.triggerMidi(message.getNoteNumber(), message.getFloatVelocity());
    } else if (message.isNoteOff()) {
        engine_.noteOff(message.getNoteNumber());
    } else if (message.isAllNotesOff() || message.isAllSoundOff()) {
        engine_.allNotesOff();
    }
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);

    const int numSamples = buffer.getNumSamples();
    auto outBus = getBusBuffer(buffer, false, 0);
    const int outChannels = outBus.getNumChannels();
    if (outChannels < 1) {
        buffer.clear();
        midi.clear();
        return;
    }

    // Safely snapshot optional sidechain input BEFORE writing synth output
    // (JUCE may alias input & output bus channel pointers in-place).
    const float* scInL = nullptr;
    const float* scInR = nullptr;
    const bool hasSc = hba::host::getSidechainPointers(*this, buffer, scInL, scInR);

    Params params = values_.snapshot();
    bool patchChanged = kick.pull(audioKick_);
    patchChanged = midiLearn().depths.pull(modulation, audioRoutes_) || patchChanged;
    patchChanged = curves.pull(audioCurves_) || patchChanged;
    if (patchChanged)
        engine_.setPatch({audioKick_.pitchCurve, audioKick_.ampCurve, audioKick_.pattern, audioRoutes_, audioCurves_});
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());

    const int audSlot = pendingAuditionSlot_.exchange(-2, std::memory_order_acq_rel);
    if (audSlot >= -1) {
        const int target = audSlot < 0 ? params.choice(ParamId::activeSlot) : audSlot;
        engine_.triggerSlot(target, pendingAuditionVel_.load(std::memory_order_relaxed));
    }

    for (int ch = 2; ch < outChannels; ++ch)
        outBus.clear(ch, 0, numSamples);

    Transport transportStart;
    standaloneClock_.readOrAdvance(getPlayHead(), wrapperType == wrapperType_Standalone, transportStart,
                                   engineSampleRate(), numSamples);
    // The app has no transport to stop, and the reference sub would sound as it opens.
    if (wrapperType == wrapperType_Standalone)
        transportStart.playing = false;
    lastBpm_.store(transportStart.bpm, std::memory_order_relaxed);
    const double beatsPerSample = (transportStart.bpm / 60.0) / engineSampleRate();

    hba::host::renderMidiBlock(
        outBus, midi, monoScratchR_, hasSc ? static_cast<int>(scScratchL_.size()) : numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq = seg.loop.from(seg.ppq).place(seg.ppq + static_cast<double>(offset) * beatsPerSample);
            if (hasSc) {
                std::copy_n(scInL + offset, count, scScratchL_.data());
                std::copy_n(scInR + offset, count, scScratchR_.data());
            }
            engine_.process(params, seg, left, right, count, hasSc ? scScratchL_.data() : nullptr,
                            hasSc ? scScratchR_.data() : nullptr);
        },
        [&](const juce::MidiMessage& message) {
            wheel.consume(message);
            if (message.isControllerOfType(1) || message.isControllerOfType(121))
                engine_.setModWheel(wheel.patch());
            else
                handleMidi(message);
        });

    midi.clear();
    auto report = engine_.telemetry();
    if (bypassed()) { // the hits as they play on, the meter as it is heard
        report.peakL = report.peakR = report.limiterGrDb = 0.0f;
        report.truePeakDb = TelemetrySnapshot{}.truePeakDb;
    }
    telemetry.publish(report);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto session = state.copyState();
    clickStore.appendState(session);
    writeSession(std::move(session), destination);
}

bool PluginProcessor::restoreSession(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return false;
    // A Kick Stencil 1.x session carries its parameters to 2.0's meaning first, and every parameter the session
    // does not have starts from its default (not from what this instance had).
    migrateLegacySession(session);
    ClickSample sample;
    // A malformed click child only loses the click: the parameters, curves and pattern still restore.
    ClickStore::decodeState(session, sample);
    state.replaceState(session);
    learn_.restore(session);
    clickStore.replace(std::move(sample));
    curves.reloadFromState();
    modulation.reloadFromState();
    kick.reloadFromState();
    resampler.invalidate();
    history = {};
    return true;
}

} // namespace dt

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new dt::PluginProcessor(); }
