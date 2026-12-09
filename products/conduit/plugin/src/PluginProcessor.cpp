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

inline void atomicMax(std::atomic<float>& dst, float value) noexcept {
    float cur = dst.load(std::memory_order_relaxed);
    while (value > cur && !dst.compare_exchange_weak(cur, value, std::memory_order_relaxed, std::memory_order_relaxed))
        ;
}
} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Conduit", makeParameterLayout()), values_(state), curves(state, defaultModCurves()),
      matrix(state), presets(state, curves, matrix) {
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
    widener_.prepare(samplesPerBlock);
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
    for (auto& d : dryDelay_)
        d.clear();
    notes_.clear();
    midiState_ = {};
    wasBypassed_ = false;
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
    for (auto& d : dryDelay_)
        d.prepare(engine_.latencySamples());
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

void PluginProcessor::advanceDryDelay(juce::AudioBuffer<float>& buffer, int channels, bool bypassed) {
    for (int ch = 0; ch < std::min(channels, static_cast<int>(dryDelay_.size())); ++ch) {
        auto& d = dryDelay_[static_cast<std::size_t>(ch)];
        auto* data = buffer.getWritePointer(ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i) {
            const float dry = d.process(data[i]);
            if (bypassed)
                data[i] = dry;
        }
    }
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);
    wasBypassed_ = true;
    advanceDryDelay(buffer, widener_.widen(*this, buffer), true);
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();

    // Clear live meters and publish an idle telemetry snapshot so bypassed UI displays don't freeze on stale peaks.
    meterPeakL_.store(0.0f, std::memory_order_relaxed);
    meterPeakR_.store(0.0f, std::memory_order_relaxed);
    meterGrDb_.store(0.0f, std::memory_order_relaxed);
    EngineTelemetry idle{};
    idle.sampleRate = sampleRate_.load(std::memory_order_relaxed);
    idle.osFactor = engine_.telemetry().osFactor;
    idle.latencySamples = engine_.latencySamples();
    telemetry_.publish(idle);
    liveTelemetry_.store(true, std::memory_order_release);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    if (wasBypassed_) {
        engine_.reset();
        wasBypassed_ = false;
    }

    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (matrix.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);

    // The sidechain (input bus 1), and a mono track on a stereo output played on both sides.
    const float* scBaseL = nullptr;
    const float* scBaseR = nullptr;
    const int mainCh = std::min(widener_.widen(*this, buffer, scBaseL, scBaseR), 2);
    if (mainCh <= 0)
        return;
    const bool hasSc = scBaseL != nullptr;
    advanceDryDelay(buffer, mainCh, false);

    const Params params = values_.snapshot();
    engine_.setParams(params);

    const TransportState baseTr = readTransport(numSamples);
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    const double beatsPerSample = (std::clamp(baseTr.bpm, 20.0, 320.0) / 60.0) / std::max(sr, 8000.0);

    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;

    float hostPeakL = 0.0f;
    float hostPeakR = 0.0f;
    float hostMaxGrDb = 0.0f;
    double hostRmsSq = 0.0;
    bool hostSounding = false;

    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, kMaxSubBlock,
        [&](int offset, int count, float* leftPtr, float* rightPtr) {
            if (isMono)
                std::memcpy(rightPtr, leftPtr, static_cast<std::size_t>(count) * sizeof(float));

            TransportState tr = baseTr;
            if (tr.playing)
                tr.ppq = baseTr.ppq + static_cast<double>(offset) * beatsPerSample;

            MidiState chunkMidi = midiState_;
            midiState_.noteOn = false;

            const float* scL = hasSc ? (scBaseL + offset) : nullptr;
            const float* scR = hasSc ? (scBaseR + offset) : nullptr;

            engine_.process(leftPtr, rightPtr, leftPtr, rightPtr, count, tr, chunkMidi, scL, scR);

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
    atomicMax(meterPeakL_, hostPeakL);
    atomicMax(meterPeakR_, hostPeakR);
    atomicMax(meterGrDb_, hostMaxGrDb);
    telemetry_.publish(snap);
    liveTelemetry_.store(true, std::memory_order_release);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto copy = state.copyState();
    learn_.save(copy);
    if (auto xml = copy.createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    if (auto xml = getXmlFromBinary(data, size)) {
        if (xml->hasTagName(state.state.getType())) {
            auto tree = juce::ValueTree::fromXml(*xml);
            for (const auto& s : kParams) {
                const juce::String id(std::string(s.key));
                if (!tree.getChildWithProperty("id", id).isValid()) {
                    juce::ValueTree param("PARAM");
                    param.setProperty("id", id, nullptr);
                    param.setProperty("value", s.def, nullptr);
                    tree.appendChild(param, nullptr);
                }
            }
            const std::string restoredPreset = tree.hasProperty(Presets::kPresetProp)
                                                   ? tree.getProperty(Presets::kPresetProp).toString().toStdString()
                                                   : std::string{};

            suppressParamPrepare_.store(true, std::memory_order_release);
            state.replaceState(tree);
            learn_.restore(tree);
            suppressParamPrepare_.store(false, std::memory_order_release);

            curves.reloadFromState();
            matrix.reloadFromState();
            presets.setCurrentName(restoredPreset, false);

            pendingPrepare_.store(true, std::memory_order_release);
            pendingStateRestore_.store(true, std::memory_order_release);

            auto* mm = juce::MessageManager::getInstanceWithoutCreating();
            if (mm == nullptr || mm->isThisTheMessageThread())
                servicePendingTasks();
        }
    }
}

} // namespace cd

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new cd::PluginProcessor(); }
