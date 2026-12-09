// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>

namespace tg {

namespace {
const juce::String kQualityId{"quality"};
const juce::String kVoicingPackId{"voicingPack"};
} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "TorusGlide", makeParameterLayout()),
      curves(state, defaultModCurves(), juce::Identifier("TorusGlideModCurves"), true), matrix(state),
      modulation(state), presets(state, curves, matrix, modulation), values_(state) {
    presets.setPackGuard(&restoringState_, &pendingPack_);
    state.addParameterListener(kQualityId, this);
    state.addParameterListener(kVoicingPackId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    state.removeParameterListener(kVoicingPackId, this);
    cancelPendingUpdate();
}

double PluginProcessor::getTailLengthSeconds() const {
    // A one-pole release from unity reaches the engine's silence threshold after -log(threshold) time constants, at
    // the longest Release the routes can reach; Space can be modulated to its full drain time.
    const Params params = currentParams();
    double releaseMs = static_cast<double>(params[ParamId::releaseMs]);
    if (const auto dest = modDestFor(ParamId::releaseMs)) {
        const auto [low, high] = hba::core::modSumBounds(routes(), *dest, kModSources);
        (void)low;
        releaseMs = hba::core::applyModulation(modDestInfo(*dest), releaseMs, high);
    }
    return -std::log(Engine::kSilentEnvelope) * manifold::releaseTau(releaseMs) + Engine::spaceDrainSeconds(1.0) +
           pipelineTailSeconds_.load(std::memory_order_relaxed);
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate > 8000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    // Room for a full OutMidiBuffer (events take up to 9 bytes in a MidiBuffer) from
    // each kMaxRenderFrames-long engine call a block of this size makes.
    const int callsPerBlock = (blockSize_ + kMaxRenderFrames - 1) / kMaxRenderFrames;
    generatedMidi_.ensureSize(static_cast<std::size_t>(std::max(4096, callsPerBlock * OutMidiBuffer::kCapacity * 9)));
    standalonePpq_ = 0.0;
    cpuLoad.prepare(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto qualityIdx =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(sampleRate_, blockSize_, kQualityFactors[qualityIdx]);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(modulation.routes());
    engine_.setSceneMatrix(matrix.get());
    pipelineTailSeconds_.store((engine_.latencySamples() + 3.0) / sampleRate_, std::memory_order_relaxed);
    setLatencySamples(engine_.latencySamples());
}

void PluginProcessor::scheduleAsync() {
    const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
    if (mm == nullptr || mm->isThisTheMessageThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
}

// Called on whichever thread changed the parameter (automation: the audio thread). The resample is not invalidated
// here: PluginModel makes it stale once what is set has moved on and held still.
void PluginProcessor::parameterChanged(const juce::String& id, float value) {
    if (restoringState_.load(std::memory_order_relaxed))
        return;
    if (id == kQualityId) {
        pendingPrepare_.store(true, std::memory_order_release);
        scheduleAsync();
    } else if (id == kVoicingPackId) {
        pendingPack_.store(static_cast<int>(std::lround(value)), std::memory_order_release);
        scheduleAsync();
    }
}

void PluginProcessor::handleAsyncUpdate() {
    if (pendingPrepare_.exchange(false, std::memory_order_acq_rel)) {
        suspendProcessing(true);
        prepareEngine();
        suspendProcessing(false);
    }
    const int pack = pendingPack_.exchange(-1, std::memory_order_acq_rel);
    if (pack >= 0)
        matrix.loadPack(pack);
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (!layouts.getMainInputChannelSet().isDisabled())
        return false;
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

Transport PluginProcessor::readTransport(int numSamples) {
    Transport transport;
    if (const auto* playHead = getPlayHead()) {
        if (const auto position = playHead->getPosition()) {
            transport.bpm = position->getBpm().orFallback(transport.bpm);
            transport.ppq = position->getPpqPosition().orFallback(0.0);
            transport.playing = position->getIsPlaying();
            return transport;
        }
    }
    if (wrapperType == wrapperType_Standalone) {
        transport.bpm = 172.0;
        transport.ppq = standalonePpq_;
        transport.playing = true;
        standalonePpq_ += (transport.bpm / 60.0 / sampleRate_) * static_cast<double>(numSamples);
    }
    return transport;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message, bool allowKeySwitch) noexcept {
    struct Sink {
        Engine& engine;
        std::atomic<int>& lastNote;
        bool allowKS;
        void onNoteOn(int note, float velocity) noexcept {
            engine.noteOn(note, velocity, allowKS);
            if (!(allowKS && note >= 12 && note <= 15))
                lastNote.store(note, std::memory_order_relaxed);
        }
        void onNoteOff(int note) noexcept { engine.noteOff(note); }
        void onPitchBend(float semitones) noexcept { engine.pitchBend(semitones); }
        // The parser scales onPitchBend by the RPN range itself.
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool down) noexcept { engine.sustain(down); }
        void onTimbre(float norm01) noexcept { engine.setTimbre(norm01); }
        void onChannelPressure(float norm01) noexcept { engine.setAftertouch(norm01); }
        void onPolyAftertouch(int, float norm01) noexcept { engine.setAftertouch(norm01); }
        void onResetControllers() noexcept {
            engine.sustain(false);
            engine.setModWheel(0.0f);
            engine.setTimbre(0.5f);
            engine.setAftertouch(0.0f);
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };
    midiParser_.process(message, Sink{engine_, lastNote_, allowKeySwitch});
}

// A learned controller moves its parameter while bypassed too; emit MPE all-notes-off and clear meters.
void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    juce::AudioProcessor::processBlockBypassed(buffer, midi);
    engine_.flushBypass(&outMidi_);
    for (int i = 0; i < outMidi_.count; ++i) {
        const auto& ev = outMidi_.events[static_cast<std::size_t>(i)];
        if (ev.size > 0 && ev.size <= 3)
            midi.addEvent(ev.data, ev.size, 0);
    }
    published_ = engine_.telemetry();
    telemetry.publish(published_);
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
    if (modulation.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    if (matrix.pull(audioMatrix_))
        engine_.setSceneMatrix(audioMatrix_);
    if (clearKeySwitchRequested_.exchange(false, std::memory_order_acq_rel))
        engine_.clearKeySwitch();
    const bool allowKeySwitch = params.flag(ParamId::keySwitch) && params.choice(ParamId::mode) != 0;

    const bool wantAudition = auditionWanted_.load(std::memory_order_relaxed);
    const int desiredAudNote = 36 + params.choice(ParamId::rootKey); // Octave 2 (e.g., F2 = 41)
    if (wantAudition != auditionPlaying_) {
        auditionPlaying_ = wantAudition;
        if (auditionPlaying_) {
            auditionNote_ = desiredAudNote;
            engine_.noteOn(auditionNote_, kShownVelocity);
            lastNote_.store(auditionNote_, std::memory_order_relaxed);
        } else {
            engine_.noteOff(auditionNote_);
        }
    } else if (auditionPlaying_ && desiredAudNote != auditionNote_) {
        engine_.noteOff(auditionNote_);
        auditionNote_ = desiredAudNote;
        engine_.noteOn(auditionNote_, kShownVelocity);
        lastNote_.store(auditionNote_, std::memory_order_relaxed);
    }

    // Consume incoming MIDI events sample-accurately in sub-blocks if needed, then replace midi with MPE Out.

    const Transport transportStart = readTransport(numSamples);
    lastBpm_.store(transportStart.bpm, std::memory_order_relaxed);
    const double beatsPerSample = (transportStart.bpm / 60.0) / sampleRate_;

    generatedMidi_.clear();
    // The meter covers the whole host block: the engine reports each slice (split at MIDI events and at
    // kMaxRenderFrames), and the peaks, the RMS and the limiter's reduction are gathered across them.
    float peakL = 0.0f, peakR = 0.0f, gainReductionDb = 0.0f, limiterGain = 1.0f;
    double squares = 0.0;
    int rendered = 0;
    // At most kMaxRenderFrames per engine call: one call's MPE output (a bend and a
    // timbre per voice every 64+ samples) then always fits in OutMidiBuffer.
    hba::host::renderMidiBlock(
        buffer, midi, monoScratchR_, kMaxRenderFrames,
        [&](int offset, int count, float* left, float* right) {
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(offset) * beatsPerSample;
            engine_.process(params, seg, left, right, count, &outMidi_);
            const auto& slice = engine_.telemetry();
            peakL = std::max(peakL, slice.peakL);
            peakR = std::max(peakR, slice.peakR);
            gainReductionDb = std::max(gainReductionDb, slice.gainReductionDb);
            limiterGain = std::min(limiterGain, slice.limiterGain);
            squares += static_cast<double>(slice.rmsLevel) * static_cast<double>(slice.rmsLevel) * count;
            rendered += count;
            for (int i = 0; i < outMidi_.count; ++i) {
                const auto& ev = outMidi_.events[static_cast<std::size_t>(i)];
                if (ev.size > 0 && ev.size <= 3)
                    generatedMidi_.addEvent(ev.data, ev.size, offset + std::clamp(ev.sampleOffset, 0, count - 1));
            }
        },
        [&](const juce::MidiMessage& message) { handleMidi(message, allowKeySwitch); });

    midi.clear();
    if (!generatedMidi_.isEmpty())
        midi.addEvents(generatedMidi_, 0, numSamples, 0);
    published_ = engine_.telemetry();
    published_.peakL = peakL;
    published_.peakR = peakR;
    published_.gainReductionDb = gainReductionDb;
    published_.limiterGain = limiterGain;
    published_.rmsLevel = rendered > 0 ? static_cast<float>(std::sqrt(squares / rendered)) : 0.0f;
    telemetry.publish(published_);
}

PluginProcessor::Performance PluginProcessor::lastPerformance() const noexcept {
    return {lastNote_.load(std::memory_order_relaxed), lastBpm_.load(std::memory_order_relaxed)};
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto tree = state.copyState();
    learn_.save(tree);
    if (const auto xml = tree.createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    const auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return;
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names,
    // a curve, the scenes) reads as a new instance has it, not as this instance last held it. Sessions from Torus
    // Glide 2.1 and earlier are not converted: their values are in other units.
    auto session = juce::ValueTree::fromXml(*xml);
    for (const auto& spec : kParamSpecs) {
        const juce::String id(std::string(spec.key));
        if (!session.getChildWithProperty("id", id).isValid()) {
            juce::ValueTree param("PARAM");
            param.setProperty("id", id, nullptr);
            param.setProperty("value", spec.def, nullptr);
            session.appendChild(param, nullptr);
        }
    }
    restoringState_.store(true, std::memory_order_relaxed);
    pendingPack_.store(-1, std::memory_order_release);
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    matrix.reloadFromState();
    modulation.reloadFromState();
    presets.reloadFromState();
    resampler.invalidate();
    history = {}; // undo and A/B belong to the session that was replaced
    restoringState_.store(false, std::memory_order_relaxed);
    pendingPrepare_.store(true, std::memory_order_release);
    scheduleAsync();
}

} // namespace tg

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new tg::PluginProcessor(); }
