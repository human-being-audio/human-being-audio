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
      state(*this, nullptr, "Hatflux", parameterLayout()), values_(state, kParams),
      curves(state, defaultModCurves(), "HatfluxCurves", false), groove(state), modulation(state),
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
    learn_.resetWheel();
    const double sr = (sampleRate > 8000.0 && std::isfinite(sampleRate)) ? sampleRate : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    expression_ = {};
    hitCmd_.store(kNoCmd, std::memory_order_relaxed);
    chickVel_.store(0.0f, std::memory_order_relaxed);
    touchCmd_.store(kNoCmd, std::memory_order_relaxed);

    const Params snap = values_.snapshot();
    lastBendSt_ = kBendSemitones[static_cast<std::size_t>(snap.choice(ParamId::bendRange))];
    lastMpe_ = mpe.on();
    midiParser_.reset(lastBendSt_);
    midiParser_.setMpe(lastMpe_);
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
    learn_.resetWheel();
    standalonePpq_ = 0.0;
    expression_ = {};
    hitCmd_.store(kNoCmd, std::memory_order_relaxed);
    chickVel_.store(0.0f, std::memory_order_relaxed);
    touchCmd_.store(kNoCmd, std::memory_order_relaxed);
    lastMpe_ = mpe.on();
    midiParser_.reset(lastBendSt_);
    midiParser_.setMpe(lastMpe_);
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
        if (const auto position = getPlayHead()->getPosition(); position && position->getIsLooping())
            if (const auto loop = position->getLoopPoints();
                loop && std::isfinite(loop->ppqStart) && std::isfinite(loop->ppqEnd) && loop->ppqStart < loop->ppqEnd) {
                tr.loopStart = loop->ppqStart;
                tr.loopEnd = loop->ppqEnd;
            }
        lastBpm_.store(tr.bpm, std::memory_order_relaxed);
        return tr;
    }
    if (wrapperType == wrapperType_Standalone) {
        const double sr = sampleRate_.load(std::memory_order_relaxed);
        tr.bpm = 132.0;
        tr.ppq = standalonePpq_;
        // Not playing: the app has no transport to stop, and a Top-Loop groove would start as it opens.
        standalonePpq_ += (tr.bpm / 60.0 / sr) * static_cast<double>(numSamples);
        lastBpm_.store(tr.bpm, std::memory_order_relaxed);
    }
    return tr;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    const int ch = message.getChannel();
    const int member = midiParser_.isMemberChannel(ch) ? ch : 0;
    if (message.isController() && message.getControllerNumber() == 4) {
        const float gap = static_cast<float>(message.getControllerValue()) / 127.f;
        if (member)
            engine_.setChannelFoot(member, gap);
        else
            expression_.footPedal = gap;
        return;
    }

    struct Sink {
        Engine& engine;
        Expression& expr;
        int member;
        float masterRange;
        int channel;
        void onNoteOn(int note, float velocity) noexcept { engine.noteOn(note, velocity, member ? member : 1); }
        void onNoteOff(int note, float lift) noexcept { engine.noteOff(note, member ? member : 1, lift); }
        void onPitchBend(float semitones) noexcept {
            if (member)
                engine.setChannelPitchBend(member, semitones);
            else
                expr.pitchBend = std::clamp(semitones / masterRange, -1.0f, 1.0f);
        }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept {
            if (!member)
                expr.modWheel = norm01;
        }
        void onSustain(bool down) noexcept { engine.setSustain(down, member); }
        void onTimbre(float norm01) noexcept {
            if (member || channel == 1)
                engine.setChannelSlide(channel, 2.0f * norm01 - 1.0f);
        }
        void onChannelPressure(float norm01) noexcept {
            if (member)
                engine.setChannelPressure(member, norm01);
            else
                expr.aftertouch = norm01;
        }
        void onPolyAftertouch(int note, float norm01) noexcept {
            if (member)
                engine.setNotePressure(member, note, norm01);
            else
                expr.aftertouch = norm01;
        }
        void onResetControllers() noexcept {
            if (!member)
                expr = {};
            engine.resetControllers(member);
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(member); }
    };
    midiParser_.process(message, Sink{engine_, expression_, member, midiParser_.pitchBendRangeSt(), ch});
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
    if (groove.pull(audioGroove_))
        engine_.setGroove(audioGroove_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setModRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);

    const int qStep =
        renderQuality.played(params.choice(ParamId::quality), preparedOffline_.load(std::memory_order_relaxed));
    engine_.setOversamplingOverride(kQualityFactors[static_cast<std::size_t>(qStep)]);
    engine_.syncParams(params);

    const float bendSt = kBendSemitones[static_cast<std::size_t>(params.choice(ParamId::bendRange))];
    if (std::abs(bendSt - lastBendSt_) > 0.01f) {
        lastBendSt_ = bendSt;
        midiParser_.setPitchBendRange(bendSt);
    }

    if (const bool on = mpe.on(); on != lastMpe_) {
        lastMpe_ = on;
        midiParser_.reset(lastBendSt_);
        midiParser_.setMpe(on);
        expression_ = {};
        engine_.allNotesOff();
        for (int ch = 0; ch <= 16; ++ch)
            engine_.resetControllers(ch);
    }

    expression_.modWheel = wheel.patch();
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
                seg.ppq = transportStart.ppqAfter(static_cast<double>(offset) * beatsPerSample);
            engine_.process(params, seg, expression_, left, right, count);
            processed = true;
        },
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });

    midi.clear();
    if (processed)
        telemetry.publish(bypassed() ? Telemetry{} : engine_.telemetry());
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
