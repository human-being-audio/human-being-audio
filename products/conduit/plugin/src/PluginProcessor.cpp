// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace cd {

namespace {
const juce::String kQualityId{"quality"};
} // namespace

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Conduit", hba::host::makeParameterLayout(kParams)), values_(state, kParams),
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
    return engine_.tailSeconds(values_.snapshot(), matrix.routes());
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    midiParser_.reset(2.0f);
    midiState_ = {};
    notes_.clear();
    cpuLoad.prepare(sr);
    prepareEngine();
}

void PluginProcessor::reset() {
    engine_.reset();
    notes_.clear();
    midiState_ = {};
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
    audioRoutes_ = matrix.routes();
    engine_.setModCurves(audioCurves_);
    engine_.setRoutes(audioRoutes_);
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
        history = {};
        exporter.invalidate();
    }
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isEffectLayoutSupported(layouts);
}

TransportState PluginProcessor::readTransport(int numSamples) {
    TransportState tr;
    if (const auto* playHead = getPlayHead()) {
        if (const auto pos = playHead->getPosition()) {
            const double rawBpm = pos->getBpm().orFallback(tr.bpm);
            tr.bpm = std::isfinite(rawBpm) ? std::clamp(rawBpm, 20.0, 320.0) : 128.0;
            const auto ppq = pos->getPpqPosition();
            const double rawPpq = ppq.orFallback(0.0);
            tr.hasPpq = ppq.hasValue() && std::isfinite(rawPpq);
            tr.ppq = tr.hasPpq ? rawPpq : 0.0;
            tr.playing = pos->getIsPlaying();
            lastBpm_.store(tr.bpm, std::memory_order_relaxed);
            return tr;
        }
    }
    if (wrapperType == wrapperType_Standalone) {
        tr.bpm = 128.0;
        tr.ppq = standalonePpq_;
        tr.hasPpq = true;
        tr.playing = true;
        standalonePpq_ +=
            (tr.bpm / 60.0 / sampleRate_.load(std::memory_order_relaxed)) * static_cast<double>(numSamples);
        lastBpm_.store(tr.bpm, std::memory_order_relaxed);
    }
    return tr;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        MidiState& state;
        hba::dsp::NoteStack& notes;
        void onNoteOn(int note, float) noexcept {
            const int n = std::clamp(note, 0, 127);
            notes.push(n);
            state.lastNote = n;
            state.gate = true;
            state.noteOn = true;
        }
        void onNoteOff(int note) noexcept {
            notes.remove(std::clamp(note, 0, 127));
            if (!notes.empty())
                state.lastNote = notes.top();
            else
                state.gate = false;
        }
        void onPitchBend(float) noexcept {}
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { state.wheel = std::clamp(norm01, 0.0f, 1.0f); }
        void onSustain(bool) noexcept {}
        void onTimbre(float) noexcept {}
        void onChannelPressure(float norm01) noexcept { state.pressure = std::clamp(norm01, 0.0f, 1.0f); }
        void onPolyAftertouch(int, float norm01) noexcept { state.pressure = std::clamp(norm01, 0.0f, 1.0f); }
        void onResetControllers() noexcept {
            state.wheel = 0.0f;
            state.pressure = 0.0f;
            state.gate = false;
            notes.clear();
        }
        void onAllNotesOff() noexcept {
            state.gate = false;
            notes.clear();
        }
    };
    midiParser_.process(message, Sink{midiState_, notes_});
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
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
    if (numSamples <= 0)
        return;

    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (matrix.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);

    const hba::host::MonoInputWidener input(*this, buffer);
    const int mainCh = input.channels();
    if (mainCh <= 0)
        return;
    if (input.advance(dryDelay_))
        engine_.clearAudio();

    const Params params = values_.snapshot();
    engine_.setParams(params);

    const TransportState baseTr = readTransport(numSamples);
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    const double beatsPerSample = (std::clamp(baseTr.bpm, 20.0, 320.0) / 60.0) / std::max(sr, 8000.0);

    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);

    float hostPeakL = 0.0f;
    float hostPeakR = 0.0f;
    float hostMaxGrDb = 0.0f;
    double hostRmsSq = 0.0;
    bool hostSounding = false;

    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, kMaxSubBlock,
        [&](int offset, int count, float* leftPtr, float* rightPtr) {
            const auto [scL, scR] = input.widen(offset, count, leftPtr, rightPtr, monoScratchR_);

            TransportState tr = baseTr;
            if (tr.playing)
                tr.ppq = baseTr.ppq + static_cast<double>(offset) * beatsPerSample;

            MidiState chunkMidi = midiState_;
            midiState_.noteOn = false;

            engine_.process(leftPtr, rightPtr, leftPtr, rightPtr, count, tr, chunkMidi, scL, scR);
            dryDelay_.blend(offset, count, leftPtr, rightPtr);

            const auto& chunkTel = engine_.telemetry();
            hostPeakL = std::max(hostPeakL, chunkTel.outPeakL);
            hostPeakR = std::max(hostPeakR, chunkTel.outPeakR);
            hostMaxGrDb = std::max(hostMaxGrDb, chunkTel.gainReductionDb);
            hostRmsSq +=
                static_cast<double>(chunkTel.rms) * static_cast<double>(chunkTel.rms) * static_cast<double>(count);
            hostSounding = hostSounding || chunkTel.sounding;
        },
        [&](const juce::MidiMessage& message) { handleMidi(message); });
    midi.clear();

    auto snap = engine_.telemetry();
    snap.outPeakL = hostPeakL;
    snap.outPeakR = hostPeakR;
    snap.gainReductionDb = hostMaxGrDb;
    snap.rms = static_cast<float>(std::sqrt(hostRmsSq / std::max(1.0, static_cast<double>(numSamples))));
    snap.sounding = hostSounding || snap.rms > 1.0e-4f || params.choice(ParamId::auditionScene) != 0;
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

void PluginProcessor::setStateInformation(const void* data, int size) {
    auto tree = readSession(data, size);
    if (!tree.isValid())
        return;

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
}

} // namespace cd

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new cd::PluginProcessor(); }
