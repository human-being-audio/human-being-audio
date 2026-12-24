// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace bn {

namespace {
const juce::String kQualityId{"quality"};
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "Backplane", hba::host::makeParameterLayout(kParams)), values_(state, kParams),
      curves(state, defaultModCurves()), matrix(state), presets(state, curves, matrix) {
    state.addParameterListener(kQualityId, this);
    renderQuality.onChange = [this] { exporter.invalidate(); };
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(30);
}

PluginProcessor::~PluginProcessor() {
    stopTimer();
    state.removeParameterListener(kQualityId, this);
}

double PluginProcessor::getTailLengthSeconds() const {
    return engine_.tailSeconds(values_.snapshot(), playedRoutes());
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    learn_.resetWheel();
    const double sr = sampleRate > 8000.0 ? sampleRate : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standaloneClock_.reset();
    midiParser_.reset(2.0f);
    midiState_ = {};
    presses_ = {};
    notes_.clear();
    cpuLoad.prepare(sr);
    prepareEngine();
}

void PluginProcessor::reset() {
    learn_.resetWheel();
    engine_.reset();
    midiParser_.reset(2.0f);
    midiState_ = {};
    presses_ = {};
    notes_.clear();
}

void PluginProcessor::prepareEngine() {
    Params params = values_.snapshot();
    // The engine takes its FFT size and oversampling from the Quality it is prepared with and keeps them until the
    // next prepare, whatever the blocks' parameters say.
    params[ParamId::quality] =
        static_cast<float>(renderQuality.played(params.choice(ParamId::quality), isNonRealtime()));
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    engine_.setParams(params);
    audioCurves_ = curves.all();
    midiLearn().depths.prepared(matrix, audioRoutes_);
    audioLutCurve_ = matrix.lutCurve();
    engine_.setModCurves(audioCurves_);
    engine_.setRoutes(audioRoutes_);
    engine_.setLutCurve(audioLutCurve_);
    engine_.prepare(sr, std::min(blockSize_, kMaxSubBlock));
    dryDelay_.prepare(engine_.latencySamples(), sr);
    setLatencySamples(engine_.latencySamples());
}

void PluginProcessor::parameterChanged(const juce::String& id, float) {
    // STRICTLY ATOMIC-ONLY: JUCE can call parameterChanged() synchronously on the real-time audio thread!
    if (id == kQualityId) {
        if (!suppressParamPrepare_.load(std::memory_order_acquire))
            pendingPrepare_.store(true, std::memory_order_release);
    }
}

void PluginProcessor::timerCallback() { servicePendingTasks(); }

void PluginProcessor::servicePendingTasks() {
    if (pendingPrepare_.exchange(false, std::memory_order_acq_rel)) {
        suspendProcessing(true);
        prepareEngine();
        suspendProcessing(false);
        exporter.invalidate();
    }
    if (pendingStateRestore_.exchange(false, std::memory_order_acq_rel)) {
        history = {}; // undo and A/B belong to the session that was replaced
        exporter.invalidate();
    }
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isEffectLayoutSupported(layouts);
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        MidiState& state;
        std::array<int, 128>& presses;
        hba::dsp::NoteStack& notes;
        void letGo() noexcept {
            state.gate = false;
            presses = {};
            notes.clear();
        }
        void onNoteOn(int note, float) noexcept {
            state.lastNote = std::clamp(note, 0, 127);
            state.gate = true;
            state.noteOn = true;
            ++presses[static_cast<std::size_t>(state.lastNote)];
            notes.push(state.lastNote);
        }
        // A note held on two channels, as an MPE controller can, is held until both let go.
        void onNoteOff(int note) noexcept {
            int& count = presses[static_cast<std::size_t>(std::clamp(note, 0, 127))];
            if (count == 0 || --count > 0)
                return;
            notes.remove(note);
            if (notes.empty())
                letGo();
            else
                state.lastNote = notes.top();
        }
        void onPitchBend(float) noexcept {}
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float) noexcept {}
        void onSustain(bool) noexcept {}
        void onTimbre(float) noexcept {}
        void onChannelPressure(float norm01) noexcept { state.pressure = std::clamp(norm01, 0.0f, 1.0f); }
        void onPolyAftertouch(int, float norm01) noexcept { state.pressure = std::clamp(norm01, 0.0f, 1.0f); }
        void onResetControllers() noexcept {
            state.pressure = 0.0f;
            letGo();
        }
        void onAllNotesOff() noexcept { letGo(); }
    };
    midiParser_.process(message, Sink{midiState_, presses_, notes_});
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    hba::host::takeMidi(midi, [this](const juce::MidiMessage& message) { handleMidi(message); });
    midiState_.noteOn = false; // it struck nothing
    if (channels < 1)
        return;
    const auto passing =
        hba::host::samplePeaks(buffer.getReadPointer(0), buffer.getReadPointer(channels - 1), buffer.getNumSamples());
    // The meter shows what passes and nothing reduces it; the engine shows at rest. What the effect played before
    // the bypass is dropped once, so the peaks of every bypassed block wait for the editor as played ones do.
    if (!meteringBypass_) {
        meterPeakL_.takePeak();
        meterPeakR_.takePeak();
        meterGrDb_.takePeak();
        meteringBypass_ = true;
    }
    meterPeakL_.publishPeak(passing.left);
    meterPeakR_.publishPeak(passing.right);
    EngineTelemetry rest{};
    rest.outPeakL = passing.left;
    rest.outPeakR = passing.right;
    rest.sampleRate = sampleRate_.load(std::memory_order_relaxed);
    rest.osFactor = engine_.telemetry().osFactor;
    rest.latencySamples = engine_.latencySamples();
    telemetry_.publish(rest);
    liveTelemetry_.store(true, std::memory_order_release);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);
    meteringBypass_ = false;
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) {
        hba::host::takeMidi(midi, [this](const juce::MidiMessage& message) { handleMidi(message); });
        return;
    }

    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(matrix, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    if (matrix.pullLut(audioLutCurve_))
        engine_.setLutCurve(audioLutCurve_);

    // A mono track on a stereo output plays on both sides without clobbering sidechain L on channel 1.
    const hba::host::MonoInputWidener input(*this, buffer);
    const int mainCh = std::min(input.channels(), 2);
    if (mainCh <= 0)
        return;
    if (input.advance(dryDelay_))
        engine_.clearAudio();

    Params params = values_.snapshot();
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    midiState_.wheel = wheel.patch();
    engine_.setParams(params);

    const double sr = sampleRate_.load(std::memory_order_relaxed);
    TransportState baseTr;
    if (standaloneClock_.readOrAdvance(getPlayHead(), wrapperType == wrapperType_Standalone, baseTr, sr, numSamples))
        lastBpm_.store(baseTr.bpm, std::memory_order_relaxed);
    const double beatsPerSample = (std::clamp(baseTr.bpm, kMinBpm, kMaxBpm) / 60.0) / std::max(sr, 8000.0);

    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);

    float hostPeakL = 0.0f;
    float hostPeakR = 0.0f;
    float hostMaxGrDb = 0.0f;
    double hostRmsSq = 0.0;

    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, kMaxSubBlock,
        [&](int offset, int count, float* leftPtr, float* rightPtr) {
            const auto [scL, scR] = input.widen(offset, count, leftPtr, rightPtr, monoScratchR_);

            TransportState tr = baseTr;
            if (tr.playing)
                tr.ppq = baseTr.ppq + static_cast<double>(offset) * beatsPerSample;

            const MidiState sliceMidi = midiState_;
            midiState_.noteOn = false;

            engine_.process(leftPtr, rightPtr, leftPtr, rightPtr, count, tr, sliceMidi, scL, scR);
            dryDelay_.blend(offset, count, leftPtr, rightPtr);

            const auto& sliceTel = engine_.telemetry();
            hostPeakL = std::max(hostPeakL, sliceTel.outPeakL);
            hostPeakR = std::max(hostPeakR, sliceTel.outPeakR);
            hostMaxGrDb = std::max(hostMaxGrDb, sliceTel.gainReductionDb);
            hostRmsSq +=
                static_cast<double>(sliceTel.rms) * static_cast<double>(sliceTel.rms) * static_cast<double>(count);
        },
        [&](const juce::MidiMessage& message) {
            const float previous = params[macroParam(0)];
            if (!wheel.consume(message))
                handleMidi(message);
            midiState_.wheel = wheel.patch();
            if (previous != params[macroParam(0)])
                engine_.setParams(params);
        });
    midi.clear();

    auto snap = engine_.telemetry();
    snap.outPeakL = hostPeakL;
    snap.outPeakR = hostPeakR;
    snap.gainReductionDb = hostMaxGrDb;
    snap.rms = static_cast<float>(std::sqrt(hostRmsSq / std::max(1.0, static_cast<double>(numSamples))));
    snap.sounding = snap.rms > 1.0e-4f || params.choice(ParamId::auditionLoop) != 0;
    meterPeakL_.publishPeak(hostPeakL);
    meterPeakR_.publishPeak(hostPeakR);
    meterGrDb_.publishPeak(hostMaxGrDb);
    telemetry_.publish(snap);
    liveTelemetry_.store(true, std::memory_order_release);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
}

bool PluginProcessor::restoreSession(const void* data, int size) {
    auto tree = readSession(data, size);
    if (!tree.isValid())
        return false;

    suppressParamPrepare_.store(true, std::memory_order_release);
    state.replaceState(tree);
    learn_.restore(tree);
    suppressParamPrepare_.store(false, std::memory_order_release);

    curves.reloadFromState();
    matrix.reloadFromState();

    pendingPrepare_.store(true, std::memory_order_release);
    pendingStateRestore_.store(true, std::memory_order_release);

    auto* mm = juce::MessageManager::getInstanceWithoutCreating();
    if (mm == nullptr || mm->isThisTheMessageThread())
        servicePendingTasks();
    return true;
}

} // namespace bn

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new bn::PluginProcessor(); }
