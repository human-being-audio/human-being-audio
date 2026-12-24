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

// What Subprint 1's lane Targets moved at full depth (its kLaneSpans): the filters three octaves, Sub Phase 180°,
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
      state(*this, nullptr, "Subprint", hba::host::makeParameterLayout(kParams)), values_(state, kParams),
      curves(state, defaultModCurves(), juce::Identifier("SubprintCurves"), true), matrix(state),
      printStore([this](const PrintStore::Playing& playing) { play(playing); }),
      presets(
          state, curves, matrix,
          [this](const Preset& preset) {
              printStore.setPrints(printRecipes(preset, currentSampleRate(), lastPerformance().bpm));
          },
          [this](Preset& preset) {
              if (const auto recipes = printStore.recipes(); !recipes.empty())
                  keepPrints(preset, recipes);
              else if (const auto print = printStore.playing()) // over an import: made again from the preset's sound
                  keepPrints(preset, std::vector(static_cast<std::size_t>(std::clamp(print->generation - 1, 1, 3)),
                                                 PrintRecipe{preset, 48000.0, 172.0, print->rootMidiNote}));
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
    learn_.resetWheel();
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
    audioCurves_ = curves.all();
    midiLearn().depths.prepared(matrix, audioRoutes_);
    audioSolo_ = solo_.get();
    applyPatch();
    auditionPlaying_ = false;
    const int bendChoice = std::clamp(p.choice(ParamId::bendRange), 0, static_cast<int>(kBendSemitones.size()) - 1);
    lastBendChoice_ = bendChoice;
    lastMpe_ = mpe.on();
    midiParser_.reset(static_cast<float>(kBendSemitones[static_cast<std::size_t>(bendChoice)]));
    midiParser_.setMpe(lastMpe_);
    engine_.resetChannels();
    resetMidiParser_.store(false, std::memory_order_relaxed);
    setLatencySamples(engine_.latencySamples());
}

void PluginProcessor::play(const PrintStore::Playing& playing) {
    Solo solo;
    if (playing.solo)
        solo = {true, playing.kind, playing.solo->params, printedRoutes(playing.solo->routes), playing.solo->curves};
    engine_.publishPrint(playing.print);
    solo_.set(solo);
}

void PluginProcessor::applyPatch() noexcept {
    engine_.setModCurves(audioSolo_.on ? audioSolo_.curves : audioCurves_);
    engine_.setRoutes(audioSolo_.on ? audioSolo_.routes : audioRoutes_);
}

void PluginProcessor::setNonRealtime(bool offline) noexcept {
    AudioProcessor::setNonRealtime(offline);
    if (offline) {
        printStore.setSolo(false);
        printStore.waitForIdle(30000);
    }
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

void PluginProcessor::reset() {
    learn_.resetWheel();
    engine_.reset();
    resetMidiParser_.store(true, std::memory_order_release);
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
        void onPitchBendRange(float) noexcept {} // the parser scales every bend it hands on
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

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi, mpe.on());

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numChannels < 1) {
        buffer.clear();
        midi.clear();
        return;
    }

    const bool newCurves = curves.pull(audioCurves_), newRoutes = midiLearn().depths.pull(matrix, audioRoutes_);
    if (solo_.pull(audioSolo_) || newCurves || newRoutes)
        applyPatch();
    const Params live = values_.snapshot();
    Params params = audioSolo_.on ? soloParams(audioSolo_.params, live, audioSolo_.kind) : live;
    if (resetMidiParser_.exchange(false, std::memory_order_acq_rel)) {
        lastBendChoice_ = -1;
        lastMpe_ = mpe.on();
        midiParser_.reset();
        midiParser_.setMpe(lastMpe_);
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
        engine_.allNotesOff();
        engine_.resetChannels();
    }

    auto wheel =
        learn_.wheel(params[macroParam(0)], audioSolo_.on ? audioSolo_.routes : audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());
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
            if (bypassed()) {
                std::fill_n(left, count, 0.0f);
                std::fill_n(right, count, 0.0f);
            }
            analysis.push(left, right, count);
        },
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });

    midi.clear();
    auto report = engine_.telemetry();
    if (bypassed()) // the voices as they play on, the meters as they are heard
        report.rms = report.subPeak = report.gainReductionDb = 0.0f;
    analysis.setTelemetry(report);
}

float PluginProcessor::exportWheel(float& macro1) const {
    const auto& table = learn_.table();
    if (table.wheelMode() != hba::host::MidiLearn::WheelMode::automatic)
        return learn_.exportWheel(macro1);
    const float held = std::max(table.macroWheel(), table.patchWheel()); // one of them has it, the other is at rest
    const bool routed = std::ranges::any_of(playedRoutes(), [](const ModRoute& route) {
        return route.source == ModSource::wheel || (route.source != ModSource::off && route.via == ModSource::wheel);
    });
    if (routed)
        return held;
    macro1 += (1.0f - macro1) * held;
    return 0.0f;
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
    printStore.print({{p, playedRoutes(), curves.all(), matrix.macroNames()},
                      currentSampleRate(),
                      perf.bpm,
                      soundingMidiFor(perf.note, p)},
                     stackGeneration);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto session = state.copyState();
    printStore.appendState(session);
    writeSession(std::move(session), destination);
}

bool PluginProcessor::restoreSession(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return false;
    PrintStore::Snapshot print;
    if (!PrintStore::decodeState(session, print))
        return false;
    restoringState_.store(true, std::memory_order_release);
    const auto lanes =
        hba::host::migrateLegacyLanes<ModMatrix>(session, defaultRoutes(), legacyLaneTargets(), kModCount, false);
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    matrix.reloadFromState();
    if (lanes)
        matrix.setRoutes(*lanes);
    printStore.recoverLegacy(print, {currentParams(), matrix.routes(), curves.all(), matrix.macroNames()},
                             currentSampleRate());
    printStore.restore(std::move(print));
    printStore.waitForIdle(30000); // a host may bounce as soon as the session is open
    resampler.invalidate();
    resetMidiParser_.store(true, std::memory_order_release);
    history = {};
    restoringState_.store(false, std::memory_order_release);
    if (pendingPrepare_.load(std::memory_order_acquire))
        schedulePrepare();
    return true;
}

} // namespace ln

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ln::PluginProcessor(); }
