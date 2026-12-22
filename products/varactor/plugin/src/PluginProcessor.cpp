// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>

namespace vr {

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
      state(*this, nullptr, "Varactor", parameterLayout()), values_(state, kParams),
      curves(state, defaultModCurves(), "VaractorCurves", false), sequence(state), modulation(state),
      presets(state, curves, sequence, modulation) {
    renderQuality.onChange = [this] {
        triggerAsyncUpdate();
        bouncer.invalidate();
    };
    state.addParameterListener("quality", this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener("quality", this);
    stopUpdates();
}

void PluginProcessor::syncQualityLatency() {
    const int qStep = renderQuality.played(values_.snapshot().choice(ParamId::quality),
                                           preparedOffline_.load(std::memory_order_relaxed));
    const int factor = kQualityFactors[static_cast<std::size_t>(qStep)];
    engine_.setOversamplingOverride(factor);
    setLatencySamples(Engine::latencyForOversampling(factor));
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
        presets.reloadFromState();
        history = {};
    }
    syncQualityLatency();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
    const double sr = (sampleRate > 8000.0 && std::isfinite(sampleRate)) ? sampleRate : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    expression_ = {};
    pendingPing_.store(0.0f, std::memory_order_relaxed);
    touchCmd_.store(kNoTouchCmd, std::memory_order_relaxed);
    const Params snap = values_.snapshot();
    lastBendChoice_ = std::clamp(snap.choice(ParamId::bendRange), 0, static_cast<int>(kBendSemitones.size()) - 1);
    lastMpe_ = mpe.on();
    midiParser_.reset(static_cast<float>(kBendSemitones[static_cast<std::size_t>(lastBendChoice_)]));
    midiParser_.setMpe(lastMpe_);
    preparedOffline_.store(isNonRealtime(), std::memory_order_relaxed);
    const int qStep = renderQuality.played(snap.choice(ParamId::quality), isNonRealtime());
    const int factor = kQualityFactors[static_cast<std::size_t>(qStep)];
    engine_.setOversamplingOverride(factor);
    cpuLoad.prepare(sr);
    engine_.prepare(sr, blockSize_);
    engine_.setRoutes(modulation.routes());
    engine_.setModCurves(curves.all());
    engine_.setSequence(sequence.get());
    engine_.syncParams(snap);
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
    setLatencySamples(Engine::latencyForOversampling(factor));
    telemetry.publish(TelemetrySnapshot{});
}

void PluginProcessor::reset() {
    learn_.resetWheel();
    standalonePpq_ = 0.0;
    expression_ = {};
    pendingPing_.store(0.0f, std::memory_order_relaxed);
    touchCmd_.store(kNoTouchCmd, std::memory_order_relaxed);
    midiParser_.reset(static_cast<float>(kBendSemitones[static_cast<std::size_t>(lastBendChoice_)]));
    midiParser_.setMpe(lastMpe_);
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
    engine_.reset();
    telemetry.publish(TelemetrySnapshot{});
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
    const float bendDiv = std::max(1.0f, midiParser_.pitchBendRangeSt());

    struct Sink {
        Engine& engine;
        Expression& expr;
        int member;
        float bendDiv;

        void onNoteOn(int note, float velocity) noexcept { engine.noteOn(note, velocity, member > 0 ? member : 1); }
        void onNoteOff(int note, float velocity) noexcept { engine.noteOff(note, member > 0 ? member : 1, velocity); }
        void onPitchBend(float semitones) noexcept {
            if (member > 0) {
                engine.setChannelPitchBend(member, semitones);
            } else {
                expr.pitchBend = std::clamp(semitones / bendDiv, -1.0f, 1.0f);
                expr.masterBendSt = semitones;
                expr.hasMasterBendSt = true;
            }
        }
        void onPitchBendRange(float semitones) noexcept {
            if (member > 0)
                engine.setMemberBendRange(semitones);
        }
        void onModWheel(float norm01) noexcept { expr.modWheel = std::clamp(norm01, 0.0f, 1.0f); }
        void onSustain(bool down) noexcept {
            if (!member)
                expr.sustain = down;
            engine.setSustain(down, member);
        }
        void onTimbre(float norm01) noexcept {
            const float bipolar = std::clamp(2.0f * norm01 - 1.0f, -1.0f, 1.0f);
            if (member > 0)
                engine.setChannelSlide(member, bipolar);
            else
                expr.slide = bipolar;
        }
        void onChannelPressure(float norm01) noexcept {
            const float p = std::clamp(norm01, 0.0f, 1.0f);
            if (member > 0)
                engine.setChannelPressure(member, p);
            else
                expr.pressure = p;
        }
        void onPolyAftertouch(int note, float norm01) noexcept {
            engine.setNotePressure(note, std::clamp(norm01, 0.0f, 1.0f), member);
        }
        void onResetControllers() noexcept {
            if (member > 0) {
                engine.setChannelPitchBend(member, 0.0f);
                engine.setChannelSlide(member, 0.0f);
                engine.setChannelPressure(member, 0.0f);
            } else {
                expr = {};
            }
            engine.setSustain(false, member);
            engine.clearNotePressures(member);
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(member); }
    };

    const int ch = message.getChannel();
    const int member = midiParser_.isMemberChannel(ch) ? ch : 0;
    midiParser_.process(message, Sink{engine_, expression_, member, bendDiv});
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi, mpe.on());
    pendingPing_.store(0.0f, std::memory_order_relaxed);
    touchCmd_.store(kNoTouchCmd, std::memory_order_relaxed);
    engine_.allNotesOff();
    telemetry.publish(TelemetrySnapshot{});
    juce::AudioProcessor::processBlockBypassed(buffer, midi);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi, mpe.on());

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels < 1) {
        buffer.clear();
        midi.clear();
        return;
    }

    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (sequence.pull(audioSequence_))
        engine_.setSequence(audioSequence_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    expression_.modWheel = wheel.patch();

    const int qStep =
        renderQuality.played(params.choice(ParamId::quality), preparedOffline_.load(std::memory_order_relaxed));
    engine_.setOversamplingOverride(kQualityFactors[static_cast<std::size_t>(qStep)]);
    engine_.syncParams(params);

    const int bendChoice =
        std::clamp(params.choice(ParamId::bendRange), 0, static_cast<int>(kBendSemitones.size()) - 1);
    if (bendChoice != lastBendChoice_) {
        lastBendChoice_ = bendChoice;
        midiParser_.setPitchBendRange(static_cast<float>(kBendSemitones[static_cast<std::size_t>(bendChoice)]));
    }

    if (const bool mpeOn = mpe.on(); mpeOn != lastMpe_) {
        lastMpe_ = mpeOn;
        expression_ = {};
        midiParser_.setMpe(mpeOn);
        engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
        engine_.resetExpression();
        engine_.allNotesOff();
    }

    if (const float ping = pendingPing_.exchange(0.0f, std::memory_order_acq_rel); ping > 0.001f)
        engine_.triggerPing(ping);
    if (const std::uint32_t cmd = touchCmd_.exchange(kNoTouchCmd, std::memory_order_acq_rel); cmd != kNoTouchCmd) {
        engine_.setTouchPlayState((cmd & 0x10000u) != 0u, static_cast<int>(cmd & 0xffu),
                                  static_cast<int>((cmd >> 8) & 0xffu));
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
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });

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
    sequence.reloadFromState();
    modulation.reloadFromState();
    bouncer.invalidate();
    const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
    if (mm == nullptr || mm->isThisTheMessageThread()) {
        learn_.restore(state.state);
        presets.reloadFromState();
        history = {};
        syncQualityLatency();
    } else {
        pendingStateReload_.store(true, std::memory_order_release);
        triggerAsyncUpdate();
    }
}

} // namespace vr

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new vr::PluginProcessor(); }
