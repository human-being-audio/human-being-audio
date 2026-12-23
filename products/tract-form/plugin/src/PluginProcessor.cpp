// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>

namespace tf {

namespace {

// The table's own 0..1, text and typed values, as the editor has them, under the names the table gives them.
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

std::map<uint32_t, juce::String>
PluginProcessor::Extensions::getCompatibleParameterIds(const juce::VST3Interface::Id& id) const {
    using juce::VST3Interface;
    if (id != JUCE_VST3_COMPATIBLE_CLASSES)
        return {};

    // Hosts ask for an explicit mapping even when the previous class used the same parameter IDs.
    std::map<uint32_t, juce::String> ids;
    for (const auto& param : kParams) {
        const auto key = hba::host::toJuce(param.key);
        ids.emplace(convertJuceParameterId(key), key);
    }
    return ids;
}

PluginProcessor::PluginProcessor()
    : StudioProcessor(hba::host::withSynthAndSidechainBuses(BusesProperties())),
      state(*this, nullptr, "TractForm4", parameterLayout()), values_(state, kParams),
      fseq(state, defaultFseq(), "Articulation", false), curves(state, defaultModCurves(), "TractForm4Curves", false),
      modulation(state), presets(state, curves, modulation, fseq) {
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
    const int qStep = renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime());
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
    learn_.resetWheel();
    sampleRate_ = (sampleRate > 8000.0 && std::isfinite(sampleRate)) ? sampleRate : 48000.0;
    expression_ = {};
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    cpuLoad.prepare(sampleRate_);
    engine_.prepare(sampleRate_, blockSize_);
    engine_.setRoutes(modulation.routes());
    engine_.setModCurves(curves.all());
    engine_.setFseq(fseq.all());
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
    const int qStep = renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime());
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
    if (hba::host::readClockTransport(getPlayHead(), tr)) {
        lastBpm_.store(tr.bpm, std::memory_order_relaxed);
        lastBar_.store(tr.barQuarters, std::memory_order_relaxed);
        return tr;
    }
    if (wrapperType == wrapperType_Standalone) {
        tr.bpm = 120.0;
        tr.ppq = standalonePpq_;
        tr.playing = true;
        standalonePpq_ += (tr.bpm / 60.0 / sampleRate_) * static_cast<double>(numSamples);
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
    // Keep MIDI releases, controller state and the phrase clock moving while the bus is silent.
    renderBlock(buffer, midi, true);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    renderBlock(buffer, midi, false);
}

void PluginProcessor::renderBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool bypassed) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi, mpe.on());

    const int numSamples = buffer.getNumSamples();
    const int numChannels = std::min(buffer.getNumChannels(), getTotalNumOutputChannels());

    Params params = values_.snapshot();
    if (fseq.pull(audioFseq_))
        engine_.setFseq(audioFseq_);
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    expression_.modWheel = wheel.patch();

    const int qStep = renderQuality.played(params.choice(ParamId::quality), isNonRealtime());
    engine_.setOversamplingOverride(kQualityFactors[static_cast<std::size_t>(qStep)]);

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

    const Transport transportStart = readTransport(numSamples);
    engine_.prepareInput(params, transportStart);
    if (numSamples <= 0 || numChannels < 1) {
        for (const auto event : midi)
            if (event.numBytes <= 3)
                handleMidi(event.getMessage());
        buffer.clear();
        midi.clear();
        return;
    }
    const double beatsPerSample = (transportStart.bpm / 60.0) / sampleRate_;
    bool processed = false;

    const float* scL = nullptr;
    const float* scR = nullptr;
    hba::host::getSidechainPointers(*this, buffer, scL, scR);
    juce::AudioBuffer<float> output(buffer.getArrayOfWritePointers(), numChannels, numSamples);
    hba::host::renderMidiBlock(
        output, midi, monoScratchR_, numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(offset) * beatsPerSample;
            engine_.process(
                params, seg, expression_, left, right, count,
                {offset, numChannels == 1, bypassed, scL ? scL + offset : nullptr, scR ? scR + offset : nullptr});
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
    if (!data || size <= 0)
        return;
    const auto xml = getXmlFromBinary(data, size);
    if (!xml)
        return;
    juce::ValueTree tree;
    if (xml->hasTagName(state.state.getType())) {
        tree = juce::ValueTree::fromXml(*xml);
    } else if (xml->hasTagName("TractForm")) {
        // Pre-4 programs, routes and oscillator choices mean different things. Only carry
        // performance settings with the same units, and make the change clear in the library.
        tree = juce::ValueTree(state.state.getType());
        for (const auto* id : {"width", "motion", "subLevel", "ampAttack", "ampDecay", "ampSustain", "ampRelease"}) {
            const auto* param = xml->getChildByAttribute("id", id);
            if (!param || !param->hasTagName("PARAM") || !param->hasAttribute("value"))
                continue;
            const auto& spec = tf::spec(*findParam(id));
            const auto value = static_cast<float>(param->getDoubleAttribute("value"));
            if (!std::isfinite(value))
                return;
            tree.appendChild(juce::ValueTree("PARAM", {{"id", id}, {"value", clampValue(spec, value)}}), nullptr);
        }
        if (!tree.getNumChildren())
            return;
        tree.setProperty(PresetTraits::nameProperty, "Legacy settings", nullptr);
    }
    if (!tree.isValid())
        return;
    state.replaceState(tree);
    learn_.restore(state.state);
    curves.reloadFromState();
    fseq.reloadFromState();
    modulation.reloadFromState();
    if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        mm != nullptr && mm->isThisTheMessageThread())
        syncQualityLatency();
    else
        triggerAsyncUpdate();
    bouncer.invalidate();
    history = {};
}

} // namespace tf

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new tf::PluginProcessor(); }
