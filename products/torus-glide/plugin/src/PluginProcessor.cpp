// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/core/preset_json.h>
#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>

namespace tg {

namespace {
const juce::String kQualityId{"quality"};
const juce::String kVoicingPackId{"voicingPack"};

// A session from Torus Glide 2.0 or earlier (only they had the drawn lanes, whose Target every session keeps, and none
// had Motion's `mod1On`, which a session 2.1 or later saved carries beside the lanes it was converted from) holds
// its values in 2.0's units and its lanes where today has Motion modulators and routes. It is carried over as a 2.0
// preset is (parsePresetJson), so it plays as it did: the parameters a preset carries in the session's tree, and the
// curves, routes, macro names and chord scenes returned for the stores. What a preset does not carry (Quality,
// Bypass, the pad's touch and hold) stays as the session had it.
std::optional<PresetData> migrateLegacySession(juce::ValueTree& session) {
    if (!session.getChildWithProperty("id", "lane1Target").isValid() ||
        session.getChildWithProperty("id", "mod1On").isValid())
        return std::nullopt;
    auto params = hba::core::Json::object();
    for (const auto& child : session) {
        if (!child.hasType("PARAM"))
            continue;
        const auto value = static_cast<double>(child.getProperty("value"));
        if (std::isfinite(value))
            params[child.getProperty("id").toString().toStdString()] = value;
    }
    auto root = hba::core::Json::object();
    root["version"] = 1;
    root["params"] = std::move(params);
    const auto json = [](const juce::var& text) {
        return hba::core::Json::parse(text.toString().toStdString(), nullptr, false);
    };
    const auto oldCurves = session.getChildWithName("TorusGlideCurves");
    for (const char* lane : {"lane1Curve", "lane2Curve"})
        if (const auto curve = json(oldCurves.getProperty(lane)); !curve.is_discarded())
            root[lane] = curve;
    if (const auto scenes = json(session.getChildWithName("TorusGlideMatrix").getProperty("json"));
        !scenes.is_discarded())
        root["matrix"] = scenes;
    auto legacy = parsePresetJson(root.dump());
    if (!legacy)
        return std::nullopt;

    for (const auto& s : kParamSpecs) {
        if (!presetCarries(s.id))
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
    for (int i = session.getNumChildren(); --i >= 0;) {
        const auto child = session.getChild(i);
        if ((child.hasType("PARAM") && !findParam(child.getProperty("id").toString().toStdString())) ||
            child.hasType("TorusGlideCurves"))
            session.removeChild(i, nullptr);
    }
    return legacy;
}
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "TorusGlide", hba::host::makeParameterLayout(kParamSpecs)),
      curves(state, defaultModCurves(), juce::Identifier("TorusGlideModCurves"), true), matrix(state),
      modulation(state), presets(state, curves, matrix, modulation), values_(state, kParamSpecs) {
    presets.stores().suppressPack = &restoringState_;
    presets.stores().pendingPack = &pendingPack_;
    state.addParameterListener(kQualityId, this);
    state.addParameterListener(kVoicingPackId, this);
}

PluginProcessor::~PluginProcessor() {
    state.removeParameterListener(kQualityId, this);
    state.removeParameterListener(kVoicingPackId, this);
    stopUpdates();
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
    learn_.resetWheel();
    sampleRate_ = sampleRate > 8000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    // Room for a full OutMidiBuffer (events take up to 9 bytes in a MidiBuffer) from
    // each shorter MPE engine call a block of this size makes.
    const int callsPerBlock = (blockSize_ + kMpeRenderFrames - 1) / kMpeRenderFrames;
    generatedMidi_.ensureSize(static_cast<std::size_t>(std::max(4096, callsPerBlock * OutMidiBuffer::kCapacity * 9)));
    standalonePpq_ = 0.0;
    cpuLoad.prepare(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const auto qualityIdx =
        static_cast<std::size_t>(renderQuality.played(values_.snapshot().choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(sampleRate_, blockSize_, kQualityFactors[qualityIdx]);
    midiParser_.reset();
    midiParser_.setMpe(mpe.on());
    auditionPlaying_ = false;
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
    if (hba::host::readHostTransport(getPlayHead(), transport))
        return transport;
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
        int member;
        void onNoteOn(int note, float velocity) noexcept {
            if (member && !(allowKS && note >= 12 && note <= 15))
                engine.memberOn(member, note, velocity);
            else
                engine.noteOn(note, velocity, allowKS);
            if (!(allowKS && note >= 12 && note <= 15))
                lastNote.store(note, std::memory_order_relaxed);
        }
        void onNoteOff(int note, float lift) noexcept {
            if (member)
                engine.memberOff(member, note, lift);
            else
                engine.noteOff(note);
        }
        void onPitchBend(float semitones) noexcept {
            if (member)
                engine.memberBend(member, semitones);
            else
                engine.pitchBend(semitones);
        }
        // The parser scales onPitchBend by the RPN range itself.
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool down) noexcept {
            if (member)
                engine.memberSustain(member, down);
            else
                engine.sustain(down);
        }
        void onTimbre(float norm01) noexcept {
            if (member)
                engine.memberSlide(member, norm01 * 2.0f - 1.0f);
            else
                engine.setTimbre(norm01);
        }
        void onChannelPressure(float norm01) noexcept {
            if (member)
                engine.memberPressure(member, norm01);
            else
                engine.setAftertouch(norm01);
        }
        void onPolyAftertouch(int note, float norm01) noexcept {
            if (member)
                engine.memberPressure(member, norm01, note);
            else
                engine.setAftertouch(norm01);
        }
        void onResetControllers() noexcept {
            if (member) {
                engine.memberReset(member);
                return;
            }
            engine.sustain(false);
            engine.setModWheel(0.0f);
            engine.setTimbre(0.5f);
            engine.setAftertouch(0.0f);
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept {
            if (member)
                engine.memberAllOff(member);
            else
                engine.allNotesOff();
        }
    };
    const int ch = message.getChannel();
    midiParser_.process(message, Sink{engine_, lastNote_, allowKeySwitch, midiParser_.isMemberChannel(ch) ? ch : 0});
}

// A learned controller moves its parameter while bypassed too; emit MPE all-notes-off and clear meters.
void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi, mpe.on());
    juce::AudioProcessor::processBlockBypassed(buffer, midi);
    if (midiParser_.mpe()) {
        engine_.allNotesOff();
        auditionPlaying_ = false;
    }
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
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    if (matrix.pull(audioMatrix_))
        engine_.setSceneMatrix(audioMatrix_);
    if (clearKeySwitchRequested_.exchange(false, std::memory_order_acq_rel))
        engine_.clearKeySwitch();
    const bool allowKeySwitch = params.flag(ParamId::keySwitch) && params.choice(ParamId::mode) != 0;

    if (const bool on = mpe.on(); on != midiParser_.mpe()) {
        engine_.allNotesOff();
        engine_.setModWheel(0);
        engine_.pitchBend(0);
        engine_.setAftertouch(0);
        engine_.setTimbre(0.5f);
        midiParser_.reset();
        midiParser_.setMpe(on);
        auditionPlaying_ = false;
    }
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());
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
    // A fast sweep can re-strike every lane on each 64-sample tick, with a fresh pressure and slide.
    // Six such ticks plus zone configuration fit in the fixed output buffer.
    const int frames = midiParser_.mpe() ? kMpeRenderFrames : kMaxRenderFrames;
    hba::host::renderMidiBlock(
        buffer, midi, monoScratchR_, frames,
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
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message, allowKeySwitch);
        });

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
    writeSession(state.copyState(), destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names,
    // a curve, the scenes) reads as a new instance has it, not as this instance last held it.
    auto session = readSession(data, size);
    if (!session.isValid())
        return;
    const auto legacy = migrateLegacySession(session);
    restoringState_.store(true, std::memory_order_relaxed);
    pendingPack_.store(-1, std::memory_order_release);
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    matrix.reloadFromState();
    modulation.reloadFromState();
    if (legacy) {
        curves.setAll(legacy->curves);
        matrix.set(legacy->matrix);
        modulation.setRoutes(legacy->routes);
        modulation.setMacroNames(legacy->macroNames);
    }
    resampler.invalidate();
    history = {}; // undo and A/B belong to the session that was replaced
    restoringState_.store(false, std::memory_order_relaxed);
    pendingPrepare_.store(true, std::memory_order_release);
    scheduleAsync();
}

} // namespace tg

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new tg::PluginProcessor(); }
