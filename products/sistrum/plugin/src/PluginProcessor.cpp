// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>

namespace ss {

namespace {

juce::AudioProcessorValueTreeState::ParameterLayout parameterLayout() {
    return hba::host::makeParameterLayout(
        kParams,
        [](const ParamSpec& s) {
            return juce::NormalisableRange<float>(
                s.min, s.max, [s](float, float, float norm) { return fromNormalized(s, std::clamp(norm, 0.0f, 1.0f)); },
                [s](float, float, float val) { return toNormalized(s, val); });
        },
        [](const ParamSpec& s, float v) { return formatValue(s, v); },
        [](const ParamSpec& s, std::string_view text) { return parseValue(s, text); });
}

} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Sistrum", parameterLayout()), values_(state, kParams),
      curves(state, defaultModCurves(), "SistrumCurves", false), groove(state), modulation(state),
      presets(state, curves, groove, modulation, grooveLocked_) {
    renderQuality.onChange = [this] {
        triggerAsyncUpdate();
        bouncer.invalidate();
    };
    state.addParameterListener("quality", this);
}

PluginProcessor::~PluginProcessor() {
    stopUpdates();
    state.removeParameterListener("quality", this);
}

void PluginProcessor::syncQualityLatency() {
    const int qStep = renderQuality.played(values_.snapshot().choice(ParamId::quality),
                                           preparedOffline_.load(std::memory_order_relaxed));
    const int factor = kQualityFactors[static_cast<std::size_t>(qStep)];
    engine_.setOversamplingOverride(factor);
    setLatencySamples(0);
}

void PluginProcessor::parameterChanged(const juce::String&, float) {
    if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        mm != nullptr && mm->isThisTheMessageThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
}

void PluginProcessor::handleAsyncUpdate() {
    if (pendingStateReload_.exchange(false, std::memory_order_acq_rel)) {
        learn_.restore(state.state);
        grooveLocked_.store(static_cast<bool>(state.state.getProperty(kGrooveLockProp, false)),
                            std::memory_order_release);
        presets.reloadFromState();
        history = {};
    }
    syncQualityLatency();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const double sr = (sampleRate > 8000.0 && std::isfinite(sampleRate)) ? sampleRate : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    expression_ = {};
    hitCmd_.store(kNoCmd, std::memory_order_relaxed);
    chickVel_.store(0.0f, std::memory_order_relaxed);
    touchCmd_.store(kNoCmd, std::memory_order_relaxed);

    const Params snap = values_.snapshot();
    lastBendSt_ = std::clamp(snap[ParamId::bendRange], 1.0f, 24.0f);
    midiParser_.reset(lastBendSt_);
    preparedOffline_.store(isNonRealtime(), std::memory_order_relaxed);

    const int qStep = renderQuality.played(snap.choice(ParamId::quality), isNonRealtime());
    const int factor = kQualityFactors[static_cast<std::size_t>(qStep)];
    engine_.setOversamplingOverride(factor);
    cpuLoad.prepare(sr);
    engine_.prepare(sr, blockSize_);
    engine_.setModRoutes(modulation.routes());
    engine_.setModCurves(curves.all());
    engine_.setGroove(groove.get());
    engine_.syncParams(snap);
    setLatencySamples(0);
    telemetry.publish(Telemetry{});
}

void PluginProcessor::reset() {
    standalonePpq_ = 0.0;
    expression_ = {};
    hitCmd_.store(kNoCmd, std::memory_order_relaxed);
    chickVel_.store(0.0f, std::memory_order_relaxed);
    touchCmd_.store(kNoCmd, std::memory_order_relaxed);
    midiParser_.reset(lastBendSt_);
    engine_.reset();
    telemetry.publish(Telemetry{});
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (!layouts.getMainInputChannelSet().isDisabled())
        return false;
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

Transport PluginProcessor::readTransport(int numSamples) {
    Transport tr{};
    if (hba::host::readHostTransport(getPlayHead(), tr)) {
        if (!(std::isfinite(tr.bpm) && tr.bpm > 20.0 && tr.bpm < 400.0))
            tr.bpm = 132.0;
        if (!std::isfinite(tr.ppq))
            tr.ppq = 0.0;
        lastBpm_.store(tr.bpm, std::memory_order_relaxed);
        return tr;
    }
    if (wrapperType == wrapperType_Standalone) {
        const double sr = sampleRate_.load(std::memory_order_relaxed);
        tr.bpm = 132.0;
        tr.ppq = standalonePpq_;
        tr.playing = true;
        standalonePpq_ += (tr.bpm / 60.0 / sr) * static_cast<double>(numSamples);
        lastBpm_.store(tr.bpm, std::memory_order_relaxed);
    }
    return tr;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    // CC 4 = standard continuous Electronic Hi-Hat Foot Pedal Controller (0 = tight closed, 127 = wide open)
    if (message.isController() && message.getControllerNumber() == 4) {
        expression_.footPedal = std::clamp(static_cast<float>(message.getControllerValue()) / 127.0f, 0.0f, 1.0f);
        return;
    }

    const float bendDiv = std::max(1.0f, midiParser_.pitchBendRangeSt());

    struct Sink {
        Engine& engine;
        Expression& expr;
        int channel;
        float bendDiv;

        void onNoteOn(int note, float velocity) noexcept { engine.noteOn(note, velocity, channel); }
        void onNoteOff(int note) noexcept { engine.noteOff(note, channel); }
        void onPitchBend(float semitones) noexcept {
            expr.pitchBend = std::clamp(semitones / bendDiv, -1.0f, 1.0f);
            engine.setChannelPitchBend(channel, semitones);
        }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { expr.modWheel = std::clamp(norm01, 0.0f, 1.0f); }
        void onSustain(bool) noexcept {}
        void onTimbre(float norm01) noexcept {
            engine.setChannelSlide(channel, std::clamp(2.0f * norm01 - 1.0f, -1.0f, 1.0f));
        }
        void onChannelPressure(float norm01) noexcept {
            const float p = std::clamp(norm01, 0.0f, 1.0f);
            expr.aftertouch = p;
            engine.setChannelPressure(channel, p);
        }
        void onPolyAftertouch(int, float norm01) noexcept { expr.aftertouch = std::clamp(norm01, 0.0f, 1.0f); }
        void onResetControllers() noexcept { expr = {}; }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };

    const int ch = std::clamp(message.getChannel(), 1, 16);
    midiParser_.process(message, Sink{engine_, expression_, ch, bendDiv});
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    hitCmd_.store(kNoCmd, std::memory_order_relaxed);
    chickVel_.store(0.0f, std::memory_order_relaxed);
    touchCmd_.store(kNoCmd, std::memory_order_relaxed);
    engine_.allNotesOff();
    telemetry.publish(Telemetry{});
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

    const Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (groove.pull(audioGroove_))
        engine_.setGroove(audioGroove_);
    if (modulation.pull(audioRoutes_))
        engine_.setModRoutes(audioRoutes_);

    const int qStep =
        renderQuality.played(params.choice(ParamId::quality), preparedOffline_.load(std::memory_order_relaxed));
    engine_.setOversamplingOverride(kQualityFactors[static_cast<std::size_t>(qStep)]);
    engine_.syncParams(params);

    const float bendSt = std::clamp(params[ParamId::bendRange], 1.0f, 24.0f);
    if (std::abs(bendSt - lastBendSt_) > 0.01f) {
        lastBendSt_ = bendSt;
        midiParser_.setPitchBendRange(bendSt);
    }

    if (const std::uint32_t hCmd = hitCmd_.exchange(kNoCmd, std::memory_order_acq_rel); hCmd != kNoCmd) {
        const int lane = static_cast<int>((hCmd >> 16) & 0x3u);
        const float vel = static_cast<float>(hCmd & 0x7fu) / 127.0f;
        const std::uint32_t oRaw = (hCmd >> 8) & 0xffu;
        const float openOvr = (oRaw == 255u) ? -1.0f : (static_cast<float>(oRaw) / 200.0f);
        engine_.triggerHit(lane, vel, openOvr);
    }
    if (const float cv = chickVel_.exchange(0.0f, std::memory_order_acq_rel); cv > 0.01f)
        engine_.triggerPedalChick(cv);
    if (const std::uint32_t tCmd = touchCmd_.exchange(kNoCmd, std::memory_order_acq_rel); tCmd != kNoCmd) {
        const bool active = (tCmd & 0x10000u) != 0u;
        const float strike = static_cast<float>(tCmd & 0xffu) / 200.0f;
        const float clutch = static_cast<float>((tCmd >> 8) & 0xffu) / 200.0f;
        engine_.setTouchPlayState(active, strike, clutch);
    }

    const Transport transportStart = readTransport(numSamples);
    const double beatsPerSample = (transportStart.bpm / 60.0) / sampleRate_.load(std::memory_order_relaxed);
    bool processed = false;

    hba::host::renderMidiBlock(
        buffer, midi, monoScratchR_, numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(offset) * beatsPerSample;
            engine_.process(params, seg, expression_, left, right, count);
            processed = true;
        },
        [&](const juce::MidiMessage& message) { handleMidi(message); });

    midi.clear();
    if (processed)
        telemetry.publish(engine_.telemetry());
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    auto tree = readSession(data, size);
    if (!tree.isValid())
        return;
    state.replaceState(tree);
    curves.reloadFromState();
    groove.reloadFromState();
    modulation.reloadFromState();
    bouncer.invalidate();
    const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
    if (mm == nullptr || mm->isThisTheMessageThread()) {
        learn_.restore(state.state);
        grooveLocked_.store(static_cast<bool>(state.state.getProperty(kGrooveLockProp, false)),
                            std::memory_order_release);
        presets.reloadFromState();
        history = {};
        syncQualityLatency();
    } else {
        pendingStateReload_.store(true, std::memory_order_release);
        triggerAsyncUpdate();
    }
}

} // namespace ss

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ss::PluginProcessor(); }
