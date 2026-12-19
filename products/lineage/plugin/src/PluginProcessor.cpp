// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/legacy_lanes.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ln {

namespace {
const juce::String kQualityId{"quality"};
const juce::String kDroneNoteId{"droneNote"};
const juce::String kPadTouchId{"padTouch"};
const juce::String kPadHoldId{"padHold"};
const juce::String kTouchPlayId{"touchPlay"};

// What Lineage 1's lane Targets moved at full depth (its kLaneSpans): the filters three octaves, Sub Phase 180°,
// Tone, Drive and Disperse 0.55 of their travel, the rest half.
constexpr std::array<hba::host::LegacyLaneTarget<ModMatrix>, 11> legacyLaneTargets() {
    const auto move = [](ParamId id, double span) { return hba::host::legacyLaneMove<ModMatrix>(id, span); };
    using P = ParamId;
    return {{
        {move(P::filt1Hz, 3.0)},
        {move(P::filt2Hz, 3.0)},
        {move(P::tone, 0.55)},
        {move(P::drive, 0.55)},
        {move(P::strataPos, 0.5)},
        {move(P::strataSpan, 0.5)},
        {move(P::genMix, 0.5)},
        {move(P::disperse, 0.55)},
        {move(P::subPhase, 180.0)},
        {move(P::width, 0.5)},
        {move(P::density, 0.5)},
    }};
}
static_assert(hba::host::everyLegacyTargetMoves(legacyLaneTargets()));
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Lineage", hba::host::makeParameterLayout(kParams)), values_(state, kParams),
      curves(state, defaultModCurves(), juce::Identifier("LineageCurves"), true), matrix(state),
      printStore([this](PrintHandle print) { engine_.publishPrint(std::move(print)); }),
      presets(
          state, curves, matrix,
          [this](const Params& p, const ModRoutes& r, const ModCurves& c, bool autoPrint, int printRoot,
                 int printStacks) {
              if (autoPrint) {
                  const auto perf = lastPerformance();
                  // Deterministic canonical bass root from preset (never random previously played note!).
                  printStore.triggerPrint(p, r, c, currentSampleRate(), perf.bpm, printRoot, false, printStacks);
              } else {
                  printStore.clear();
              }
          },
          [this](bool& hasPrint, int& rootMidi, int& stacks) {
              if (const auto audio = printStore.snapshot().audio) {
                  hasPrint = true;
                  rootMidi = audio->rootMidiNote;
                  stacks = std::clamp(audio->generation - 2, 0, 2);
              } else {
                  hasPrint = false;
              }
          }) {
    for (const auto& s : kParams)
        state.addParameterListener(std::string(s.key), this);
}

PluginProcessor::~PluginProcessor() {
    for (const auto& s : kParams)
        state.removeParameterListener(std::string(s.key), this);
    stopUpdates();
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const double sr = std::isfinite(sampleRate) && sampleRate > 8000.0 ? sampleRate : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standaloneClock_.reset();
    analysis.setSampleRate(sr);
    cpuLoad.prepare(sr);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const Params p = values_.snapshot();
    const auto qualityIdx = static_cast<std::size_t>(renderQuality.played(p.choice(ParamId::quality), isNonRealtime()));
    engine_.prepare(currentSampleRate(), blockSize_, kQualityFactors[qualityIdx]);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(matrix.routes());
    auditionPlaying_ = false;
    const int bendChoice = std::clamp(p.choice(ParamId::bendRange), 0, static_cast<int>(kBendSemitones.size()) - 1);
    lastBendChoice_ = bendChoice;
    lastMpe_ = mpe.on();
    midiParser_.reset(static_cast<float>(kBendSemitones[static_cast<std::size_t>(bendChoice)]));
    midiParser_.setMpe(lastMpe_);
    engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
    engine_.resetChannels();
    resetMidiParser_.store(false, std::memory_order_relaxed);
    setLatencySamples(engine_.latencySamples());
}

void PluginProcessor::schedulePrepare() {
    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating()) {
        if (mm->isThisTheMessageThread())
            handleAsyncUpdate();
        else
            triggerAsyncUpdate();
    } else {
        handleAsyncUpdate();
    }
}

void PluginProcessor::parameterChanged(const juce::String& id, float value) {
    if (id != kQualityId && id != kPadTouchId && id != kPadHoldId && id != kTouchPlayId)
        resampler.invalidate();
    if (id == kDroneNoteId) {
        const int note = 24 + std::clamp(static_cast<int>(std::lround(value)), 0, 11);
        lastNote_.store(note, std::memory_order_relaxed);
    } else if (id == kQualityId) {
        pendingPrepare_.store(true, std::memory_order_release);
        if (restoringState_.load(std::memory_order_acquire))
            return;
        schedulePrepare();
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
    if (!layouts.getMainInputChannelSet().isDisabled())
        return false;
    const auto& out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    // A note on an MPE member channel, and that channel's bend, pressure, slide, pedal and All Notes Off, are its
    // voice's own. The rest, and every channel while MPE is off, reach every voice, as they always have.
    struct Sink {
        Engine& engine;
        std::atomic<int>& lastNote;
        int member;
        void onNoteOn(int note, float velocity) noexcept {
            engine.noteOn(note, velocity, member);
            lastNote.store(note, std::memory_order_relaxed);
        }
        void onNoteOff(int note, float velocity) noexcept { engine.noteOff(note, member, velocity); }
        void onPitchBend(float semitones) noexcept {
            if (member > 0)
                engine.setChannelBend(member, semitones);
            else
                engine.pitchBend(semitones);
        }
        void onPitchBendRange(float semitones) noexcept {
            if (member > 0)
                engine.setMemberBendRange(semitones);
        }
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool down) noexcept {
            if (member > 0)
                engine.setChannelSustain(member, down);
            else
                engine.sustain(down);
        }
        void onTimbre(float norm01) noexcept {
            if (member > 0)
                engine.setChannelSlide(member, norm01);
            else
                engine.setTimbre(norm01);
        }
        void onChannelPressure(float norm01) noexcept {
            if (member > 0)
                engine.setChannelPressure(member, norm01);
            else
                engine.setAftertouch(norm01);
        }
        void onPolyAftertouch(int note, float norm01) noexcept { engine.setNotePressure(note, norm01, member); }
        void onResetControllers() noexcept {
            if (member > 0) {
                engine.setChannelSustain(member, false);
                engine.setChannelBend(member, 0.0f);
                engine.setChannelSlide(member, 0.5f);
                engine.setChannelPressure(member, 0.0f);
                engine.clearNotePressures(member);
                return;
            }
            engine.sustain(false);
            engine.setModWheel(0.0f);
            engine.setTimbre(0.5f);
            engine.setAftertouch(0.0f);
            engine.clearNotePressures();
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept {
            if (member > 0)
                engine.releaseChannel(member);
            else
                engine.allNotesOff();
        }
    };
    const int channel = message.getChannel();
    midiParser_.process(message, Sink{engine_, lastNote_, midiParser_.isMemberChannel(channel) ? channel : 0});
}

// A learned controller moves its parameter while bypassed too; the rest is JUCE's own bypass.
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
    if (resetMidiParser_.exchange(false, std::memory_order_acq_rel)) {
        lastBendChoice_ = -1;
        lastMpe_ = mpe.on();
        midiParser_.reset();
        midiParser_.setMpe(lastMpe_);
        engine_.setMemberBendRange(midiParser_.memberBendRangeSt());
        engine_.resetChannels();
    }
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
        engine_.resetChannels();
    }
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (matrix.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);

    const bool wantAudition = auditionWanted_.load(std::memory_order_relaxed);
    if (wantAudition != auditionPlaying_) {
        auditionPlaying_ = wantAudition;
        if (auditionPlaying_) {
            auditionNote_ = 24 + std::clamp(params.choice(ParamId::droneNote), 0, 11);
            engine_.noteOn(auditionNote_, 0.94f);
            lastNote_.store(auditionNote_, std::memory_order_relaxed);
        } else {
            engine_.noteOff(auditionNote_);
        }
    }

    Transport transportStart;
    standaloneClock_.readOrAdvance(getPlayHead(), wrapperType == wrapperType_Standalone, transportStart,
                                   currentSampleRate(), numSamples);
    lastBpm_.store(transportStart.bpm, std::memory_order_relaxed);
    const double beatsPerSample = (transportStart.bpm / 60.0) / currentSampleRate();

    hba::host::renderMidiBlock(
        buffer, midi, monoScratchR_, numSamples,
        [&](int offset, int count, float* left, float* right) {
            Transport seg = transportStart;
            if (seg.playing)
                seg.ppq += static_cast<double>(offset) * beatsPerSample;
            engine_.process(params, seg, left, right, count);
            analysis.push(left, right, count);
        },
        [&](const juce::MidiMessage& message) { handleMidi(message); });

    midi.clear();
    analysis.setTelemetry(engine_.telemetry());
}

void PluginProcessor::setRoutes(const ModRoutes& routes) {
    matrix.setRoutes(routes);
    resampler.invalidate();
}

PluginProcessor::Performance PluginProcessor::lastPerformance() const noexcept {
    return {lastNote_.load(std::memory_order_relaxed), lastBpm_.load(std::memory_order_relaxed)};
}

void PluginProcessor::triggerPrint(bool stackGeneration) {
    const auto perf = lastPerformance();
    const Params p = currentParams();
    const int soundingRoot = soundingMidiFor(perf.note, p);
    printStore.triggerPrint(p, matrix.routes(), curves.all(), currentSampleRate(), perf.bpm, soundingRoot,
                            stackGeneration);
}

void PluginProcessor::triggerPrintSync(bool stackGeneration) {
    const auto perf = lastPerformance();
    const Params p = currentParams();
    const int soundingRoot = soundingMidiFor(perf.note, p);
    printStore.renderSync(p, matrix.routes(), curves.all(), currentSampleRate(), perf.bpm, soundingRoot,
                          stackGeneration);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto session = state.copyState();
    printStore.appendState(session);
    writeSession(std::move(session), destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return;
    PrintStore::Snapshot print;
    if (!PrintStore::decodeState(session, print))
        return;
    restoringState_.store(true, std::memory_order_release);
    const auto lanes =
        hba::host::migrateLegacyLanes<ModMatrix>(session, defaultRoutes(), legacyLaneTargets(), kModCount, false);
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    matrix.reloadFromState();
    if (lanes)
        matrix.setRoutes(*lanes);
    printStore.restoreSession(std::move(print), currentParams(), matrix.routes(), curves.all(), currentSampleRate());
    resampler.invalidate();
    resetMidiParser_.store(true, std::memory_order_release);
    history = {};
    restoringState_.store(false, std::memory_order_release);
    if (pendingPrepare_.load(std::memory_order_acquire))
        schedulePrepare();
}

} // namespace ln

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ln::PluginProcessor(); }
