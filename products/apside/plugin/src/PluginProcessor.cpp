// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>
#include <hba/host/sidechain.h>

#include <algorithm>
#include <cmath>

namespace aps {

namespace {

juce::AudioProcessorValueTreeState::ParameterLayout parameterLayout() {
    return hba::host::makeParameterLayout(
        kParams,
        [](const ParamSpec& spec) {
            return juce::NormalisableRange<float>(
                spec.min, spec.max, [spec](float, float, float norm) { return fromNormalized(spec, norm); },
                [spec](float, float, float real) { return toNormalized(spec, real); });
        },
        [](const ParamSpec& spec, float real) { return formatValue(spec, real); },
        [](const ParamSpec& spec, std::string_view text) { return parseValue(spec, text); });
}

} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(hba::host::withSynthAndSidechainBuses(BusesProperties())),
      state(*this, nullptr, "Apside", parameterLayout()), values_(state, kParams),
      curves(state, defaultModCurves(), "ApsideCurves", false), modulation(state), presets(state, curves, modulation) {
    renderQuality.onChange = [this] {
        triggerAsyncUpdate();
        bouncer.invalidate();
    };
    tuning.onChange = [this] { bouncer.invalidate(); };
    state.addParameterListener("quality", this);
}

PluginProcessor::~PluginProcessor() {
    tuning.stopUpdates();
    state.removeParameterListener("quality", this);
    stopUpdates();
}

void PluginProcessor::syncQualityLatency() {
    const int qStep = renderQuality.prepared(values_.snapshot().choice(ParamId::quality));
    const int factor = kQualityFactors[static_cast<std::size_t>(qStep)];
    setLatencySamples(Engine::latencyForOversampling(factor));
}

void PluginProcessor::parameterChanged(const juce::String&, float) {
    if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        mm != nullptr && mm->isThisTheMessageThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
}

void PluginProcessor::handleAsyncUpdate() { syncQualityLatency(); }

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    renderQuality.prepare(isNonRealtime());
    learn_.resetWheel();
    const double sr = (sampleRate > 8000.0 && std::isfinite(sampleRate)) ? sampleRate : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    expression_ = {};
    midiParser_.reset();
    lastBendChoice_ = -1;
    lastMpe_ = mpe.on();
    midiParser_.setMpe(lastMpe_);
    clock_.reset();
    cpuLoad.prepare(sr);
    engine_.prepare(sr, std::max(1, samplesPerBlock));
    engine_.setRoutes(midiLearn().depths.prepared(modulation, audioRoutes_));
    engine_.setModCurves(curves.all());
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
    const int qStep = renderQuality.prepared(values_.snapshot().choice(ParamId::quality));
    engine_.setOversamplingOverride(kQualityFactors[static_cast<std::size_t>(qStep)]);
    syncQualityLatency();
}

void PluginProcessor::reset() {
    learn_.resetWheel();
    expression_ = {};
    midiParser_.reset();
    lastBendChoice_ = -1;
    engine_.reset();
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isSynthWithSidechainLayoutSupported(layouts);
}

Transport PluginProcessor::readTransport(int numSamples) {
    Transport tr{};
    if (hba::host::readHostTransport(getPlayHead(), tr)) {
        lastBpm_.store(tr.bpm, std::memory_order_relaxed);
        return tr;
    }
    if (wrapperType == wrapperType_Standalone) {
        clock_.advance(tr, sampleRate_.load(std::memory_order_relaxed), numSamples);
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
        void onSustain(bool down) noexcept { engine.setSustain(down, member); }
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
    renderBlock(buffer, midi, true);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    renderBlock(buffer, midi, false);
}

void PluginProcessor::renderBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool isBypassed) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi, mpe.on());

    const int numSamples = std::max(0, buffer.getNumSamples());
    const int numChannels = std::min(buffer.getNumChannels(), getTotalNumOutputChannels());
    if (numChannels < 1) {
        hba::host::takeMidi(midi, [this](const juce::MidiMessage& message) { handleMidi(message); });
        buffer.clear();
        midi.clear();
        return;
    }

    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    expression_.modWheel = wheel.patch();

    const int qStep = renderQuality.prepared(params.choice(ParamId::quality));
    engine_.setOversamplingOverride(kQualityFactors[static_cast<std::size_t>(qStep)]);
    engine_.setVoicing(static_cast<VoiceMode>(params.choice(ParamId::voiceMode)),
                       static_cast<GlideMode>(params.choice(ParamId::glideMode)));

    const int bendChoice =
        std::clamp(params.choice(ParamId::bendRange), 0, static_cast<int>(kBendSemitones.size()) - 1);
    if (bendChoice != lastBendChoice_) {
        lastBendChoice_ = bendChoice;
        midiParser_.setPitchBendRange(static_cast<float>(kBendSemitones[static_cast<std::size_t>(bendChoice)]));
    }

    if (const bool mpeOn = mpe.on(); mpeOn != lastMpe_) {
        lastMpe_ = mpeOn;
        midiParser_.setMpe(mpeOn);
        engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
        engine_.allNotesOff();
        engine_.clearMemberExpression();
    }
    engine_.setTuning(tuning.syncForBlock(static_cast<double>(params[ParamId::refPitch]), lastMpe_, midi));
    if (!played.drain([this](std::uint8_t status, std::uint8_t data1, std::uint8_t data2) {
            handleMidi(juce::MidiMessage(status, data1, data2));
        }))
        engine_.allNotesOff();

    const Transport transportStart = readTransport(numSamples);
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    const double beatsPerSample = (transportStart.bpm / 60.0) / sr;
    bool processed = false;

    const float* scL = nullptr;
    const float* scR = nullptr;
    hba::host::getSidechainPointers(*this, buffer, scL, scR);
    juce::AudioBuffer<float> output(buffer.getArrayOfWritePointers(), numChannels, numSamples);
    const bool effectivelyBypassed = isBypassed || bypassed();

    hba::host::renderMidiBlock(
        output, midi, monoScratchR_, numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(offset) * beatsPerSample;
            engine_.process(params, seg, expression_, left, right, count,
                            {effectivelyBypassed, scL ? scL + offset : nullptr, scR ? scR + offset : nullptr});
            processed = true;
        },
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });

    midi.clear();
    if (!processed)
        return;
    auto shown = engine_.telemetry();
    if (effectivelyBypassed)
        shown.peakL = shown.peakR = shown.limiterGrDb = 0.0f;
    telemetry.publish(shown);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
}

bool PluginProcessor::restoreSession(const void* data, int size) {
    auto tree = readSession(data, size);
    if (!tree.isValid())
        return false;
    state.replaceState(tree);
    learn_.restore(state.state);
    curves.reloadFromState();
    modulation.reloadFromState();
    if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        mm != nullptr && mm->isThisTheMessageThread())
        syncQualityLatency();
    else
        triggerAsyncUpdate();
    bouncer.invalidate();
    return true;
}

} // namespace aps

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new aps::PluginProcessor(); }
