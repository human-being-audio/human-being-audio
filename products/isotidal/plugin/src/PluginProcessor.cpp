// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>

namespace so {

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

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Isotidal", parameterLayout()), values_(state, kParams),
      curves(state, defaultModCurves(), "IsotidalCurves", false), modulation(state),
      presets(state, curves, modulation, images) {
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
    sampleRate_ = (sampleRate >= 8000.0 && std::isfinite(sampleRate)) ? sampleRate : 48000.0;
    expression_ = {};
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    cpuLoad.prepare(sampleRate_);
    engine_.prepare(sampleRate_, blockSize_);
    engine_.setRoutes(modulation.routes());
    engine_.setModCurves(curves.all());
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
    if (!layouts.getMainInputChannelSet().isDisabled())
        return false;
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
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
    // Keep MIDI releases, controller state and tails moving while the bus is silent.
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
    const int numChannels = buffer.getNumChannels();

    Params params = values_.snapshot();
    engine_.setImage(images.pull());
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    expression_.modWheel = wheel.patch();

    const int qStep = renderQuality.played(params.choice(ParamId::quality), isNonRealtime());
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

    hba::host::renderMidiBlock(
        buffer, midi, monoScratchR_, numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(offset) * beatsPerSample;
            expression_.masterRangeSt = midiParser_.pitchBendRangeSt();
            engine_.process(params, seg, expression_, left, right, count, {offset, numChannels == 1, bypassed});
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
    auto tree = state.copyState();
    if (const auto image = images.get())
        tree.setProperty("spectralImage", juce::String(serializeImage(*image)), nullptr);
    writeSession(tree, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    auto tree = readSession(data, size);
    if (!tree.isValid())
        return;
    ImagePtr image;
    if (tree.hasProperty("spectralImage")) {
        image = parseImage(tree["spectralImage"].toString().toStdString());
        if (!image) {
            juce::Logger::writeToLog("Isotidal rejected a session with damaged spectral data.");
            return;
        }
        tree.removeProperty("spectralImage", nullptr);
    }
    images.set(std::move(image));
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
    history = {};
}

} // namespace so

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new so::PluginProcessor(); }
