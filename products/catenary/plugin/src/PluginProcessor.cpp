// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>
#include <hba/host/session_parameters.h>

#include <algorithm>
#include <cmath>

namespace ct {

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Catenary", makeParameterLayout()), values_(state),
      curves(state, defaultModCurves(), "CatenaryCurves", false),
      freeCurves(state, defaultFreeCurves(), "CatenaryFreeCurves", false), modulation(state),
      presets(state, curves, freeCurves, modulation) {
    renderQuality.onChange = [this] {
        triggerAsyncUpdate();
        bouncer.invalidate();
    };
    state.addParameterListener("quality", this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener("quality", this);
    cancelPendingUpdate();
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
    if (pendingHistoryClear_.exchange(false, std::memory_order_acq_rel))
        history = {};
    syncQualityLatency();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const double sr = (sampleRate > 8000.0 && std::isfinite(sampleRate)) ? sampleRate : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    preparedOffline_.store(isNonRealtime(), std::memory_order_relaxed);
    const int qStep = renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime());
    const int factor = kQualityFactors[static_cast<std::size_t>(qStep)];
    engine_.setOversamplingOverride(factor);
    cpuLoad.prepare(sr);
    engine_.prepare(sr, blockSize_);
    engine_.setRoutes(modulation.routes());
    engine_.setModCurves(curves.all());
    engine_.setFreeCurves(freeCurves.all());
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
    setLatencySamples(Engine::latencyForOversampling(factor));
}

void PluginProcessor::reset() {
    expression_ = {};
    midiParser_.reset(static_cast<float>(kBendSemitones[static_cast<std::size_t>(lastBendChoice_)]));
    midiParser_.setMpe(lastMpe_);
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
    engine_.reset();
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (!layouts.getMainInputChannelSet().isDisabled())
        return false;
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

Transport PluginProcessor::readTransport(int numSamples) {
    Transport tr{};
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    if (const auto* playHead = getPlayHead()) {
        if (const auto pos = playHead->getPosition()) {
            const double rawBpm = pos->getBpm().orFallback(128.0);
            tr.bpm = (std::isfinite(rawBpm) && rawBpm > 20.0 && rawBpm < 400.0) ? rawBpm : 128.0;
            const double rawPpq = pos->getPpqPosition().orFallback(0.0);
            tr.ppq = std::isfinite(rawPpq) ? rawPpq : 0.0;
            tr.playing = pos->getIsPlaying();
            lastBpm_.store(tr.bpm, std::memory_order_relaxed);
            return tr;
        }
    }
    if (wrapperType == wrapperType_Standalone) {
        tr.bpm = 128.0;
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
        void onNoteOff(int note) noexcept { engine.noteOff(note, member > 0 ? member : 1); }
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
        void onSustain(bool down) noexcept { expr.sustain = down; }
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
            engine.setNotePressure(note, std::clamp(norm01, 0.0f, 1.0f));
        }
        void onResetControllers() noexcept {
            if (member > 0) {
                engine.setChannelPitchBend(member, 0.0f);
                engine.setChannelSlide(member, 0.0f);
                engine.setChannelPressure(member, 0.0f);
            } else {
                expr = {};
                engine.clearNotePressures();
            }
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };

    const int ch = message.getChannel();
    const int member = midiParser_.isMemberChannel(ch) ? ch : 0;
    midiParser_.process(message, Sink{engine_, expression_, member, bendDiv});
}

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

    const Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (freeCurves.pull(audioFreeCurves_))
        engine_.setFreeCurves(audioFreeCurves_);
    if (modulation.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);

    const int qStep =
        renderQuality.played(params.choice(ParamId::quality), preparedOffline_.load(std::memory_order_relaxed));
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
    auto session = state.copyState();
    learn_.save(session);
    if (const auto xml = session.createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    if (data == nullptr || size <= 0)
        return;
    const auto xml = getXmlFromBinary(data, size);
    if (!xml || !xml->hasTagName(state.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml(*xml);
    if (!tree.isValid())
        return;
    hba::host::fillMissingParameters(tree, kParams);
    state.replaceState(tree);
    learn_.restore(state.state);
    curves.reloadFromState();
    freeCurves.reloadFromState();
    modulation.reloadFromState();
    presets.reloadFromState();
    bouncer.invalidate();
    if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        mm != nullptr && mm->isThisTheMessageThread()) {
        history = {};
        syncQualityLatency();
    } else {
        pendingHistoryClear_.store(true, std::memory_order_release);
        triggerAsyncUpdate();
    }
}

} // namespace ct

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ct::PluginProcessor(); }
