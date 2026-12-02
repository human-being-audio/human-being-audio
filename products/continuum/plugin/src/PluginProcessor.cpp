// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/sidechain.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace cn {

namespace {
const juce::String kQualityId{"quality"};
const juce::String kSculptModeId{"sculptMode"};
const juce::String kDelayWarpId{"delayWarp"};
const juce::String kEchoRateId{"echoRate"};
const juce::String kSculptSpreadId{"sculptSpread"};
const juce::String kSculptAmpWeightId{"sculptAmpWeight"};

inline void atomicMax(std::atomic<float>& dst, float value) noexcept {
    float cur = dst.load(std::memory_order_relaxed);
    while (value > cur && !dst.compare_exchange_weak(cur, value, std::memory_order_relaxed, std::memory_order_relaxed))
        ;
}
} // namespace

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "Continuum", makeParameterLayout()), values_(state), curves(state, defaultModCurves()),
      matrix(state), sculptStore([this](SculptHandle h) { engine_.publishSculpt(std::move(h)); },
                                 [this](CorpusHandle h) { engine_.publishUserCorpus(std::move(h)); },
                                 [this](CaptureBHandle h) { engine_.publishCaptureB(std::move(h)); }),
      presets(state, curves, matrix, [this](const Params& p, bool autoCap) {
          if (autoCap)
              triggerCaptureSculpt();
          else
              (void)p;
      }) {
    state.addParameterListener(kQualityId, this);
    state.addParameterListener(kSculptModeId, this);
    state.addParameterListener(kDelayWarpId, this);
    state.addParameterListener(kEchoRateId, this);
    state.addParameterListener(kSculptSpreadId, this);
    state.addParameterListener(kSculptAmpWeightId, this);

    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(30);
}

PluginProcessor::~PluginProcessor() {
    stopTimer();
    state.removeParameterListener(kQualityId, this);
    state.removeParameterListener(kSculptModeId, this);
    state.removeParameterListener(kDelayWarpId, this);
    state.removeParameterListener(kEchoRateId, this);
    state.removeParameterListener(kSculptSpreadId, this);
    state.removeParameterListener(kSculptAmpWeightId, this);
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const double sr = sampleRate > 8000.0 ? sampleRate : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    midiParser_.reset(2.0f);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    const Params params = values_.snapshot();
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    const int wantFft = fftSizeFor(params);
    engine_.prepare(sr, std::min(blockSize_, kMaxSubBlock), wantFft);
    audioCurves_ = curves.all();
    audioRoutes_ = matrix.routes();
    engine_.setModCurves(audioCurves_);
    engine_.setRoutes(audioRoutes_);
    for (auto& d : dryDelay_)
        d.prepare(engine_.latencySamples());
    setLatencySamples(engine_.latencySamples());
    sculptStore.rebuildUserAudioForFft(engine_.fftSize(), sr);
}

void PluginProcessor::parameterChanged(const juce::String& id, float) {
    // STRICTLY ATOMIC-ONLY: JUCE can call parameterChanged() synchronously on the real-time audio thread!
    // Never allocate, lock, or call triggerAsyncUpdate() here; the 30 Hz message-thread Timer polls these flags.
    if (id == kQualityId) {
        if (!suppressParamPrepare_.load(std::memory_order_acquire))
            pendingPrepare_.store(true, std::memory_order_release);
    } else if (id == kSculptModeId || id == kDelayWarpId || id == kEchoRateId || id == kSculptSpreadId ||
               id == kSculptAmpWeightId) {
        pendingResculpt_.store(true, std::memory_order_release);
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
        juce::String audioPath;
        bool clearAudio = false;
        {
            const juce::ScopedLock sl(restoreLock_);
            audioPath = pendingUserAudioPath_;
            clearAudio = pendingClearUserAudio_;
            pendingUserAudioPath_.clear();
            pendingClearUserAudio_ = false;
        }
        history.clearHistory();
        exporter.invalidate();
        if (clearAudio) {
            sculptStore.clearUserCorpus();
            sculptStore.clearSculpt();
        } else if (audioPath.isNotEmpty()) {
            const juce::File f(audioPath);
            if (f.existsAsFile())
                loadAudioFile(f);
        }
    }
    if (pendingResculpt_.exchange(false, std::memory_order_acq_rel)) {
        const auto p = values_.snapshot();
        sculptStore.requestResculpt(static_cast<SculptMode>(p.choice(ParamId::sculptMode)), p[ParamId::delayWarp],
                                    p[ParamId::echoRate], p[ParamId::sculptSpread], p[ParamId::sculptAmpWeight]);
        exporter.invalidate();
    }
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    if (in != juce::AudioChannelSet::stereo() && in != juce::AudioChannelSet::mono())
        return false;
    if (layouts.inputBuses.size() > 1) {
        const auto& sc = layouts.getChannelSet(true, 1);
        if (!sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

Transport PluginProcessor::readTransport(int numSamples) {
    Transport tr;
    if (const auto* playHead = getPlayHead()) {
        if (const auto pos = playHead->getPosition()) {
            tr.bpm = pos->getBpm().orFallback(tr.bpm);
            tr.ppq = pos->getPpqPosition().orFallback(0.0);
            tr.playing = pos->getIsPlaying();
            lastBpm_.store(tr.bpm, std::memory_order_relaxed);
            return tr;
        }
    }
    if (wrapperType == wrapperType_Standalone) {
        tr.bpm = 172.0;
        tr.ppq = standalonePpq_;
        tr.playing = true;
        standalonePpq_ +=
            (tr.bpm / 60.0 / sampleRate_.load(std::memory_order_relaxed)) * static_cast<double>(numSamples);
        lastBpm_.store(tr.bpm, std::memory_order_relaxed);
    }
    return tr;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        void onNoteOn(int note, float vel) noexcept { engine.noteOn(note, vel); }
        void onNoteOff(int note) noexcept { engine.noteOff(note); }
        void onPitchBend(float semitones) noexcept { engine.setPitchBend(semitones); }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool) noexcept {}
        void onTimbre(float) noexcept {}
        void onChannelPressure(float norm01) noexcept { engine.setAftertouch(norm01); }
        void onPolyAftertouch(int, float norm01) noexcept { engine.setAftertouch(norm01); }
        void onResetControllers() noexcept { engine.allNotesOff(); }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };
    midiParser_.process(message, Sink{engine_});
}

void PluginProcessor::advanceDryDelay(juce::AudioBuffer<float>& buffer, bool bypassed) {
    auto mainBus = getBusBuffer(buffer, true, 0);
    const int channels = std::min(mainBus.getNumChannels(), static_cast<int>(dryDelay_.size()));
    for (int ch = 0; ch < channels; ++ch) {
        auto& d = dryDelay_[static_cast<std::size_t>(ch)];
        auto* data = mainBus.getWritePointer(ch);
        for (int i = 0; i < mainBus.getNumSamples(); ++i) {
            const float dry = d.process(data[i]);
            if (bypassed)
                data[i] = dry;
        }
    }
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    wasBypassed_ = true;
    advanceDryDelay(buffer, true);
    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    if (wasBypassed_) {
        engine_.reset();
        wasBypassed_ = false;
    }

    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();

    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (matrix.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);

    advanceDryDelay(buffer, false);

    auto mainBus = getBusBuffer(buffer, true, 0);
    const int mainCh = mainBus.getNumChannels();
    if (mainCh <= 0)
        return;

    const float* scL = nullptr;
    const float* scR = nullptr;
    hba::host::getSidechainPointers(*this, buffer, scL, scR, 1);
    const Params params = values_.snapshot();
    const Transport baseTr = readTransport(numSamples);
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    const double beatsPerSample = (std::clamp(baseTr.bpm, 40.0, 260.0) / 60.0) / std::max(sr, 8000.0);

    float* baseL = mainBus.getWritePointer(0);
    float* baseR = mainCh > 1 ? mainBus.getWritePointer(1) : nullptr;

    float hostPeakL = 0.0f;
    float hostPeakR = 0.0f;
    float hostMaxGrDb = 0.0f;
    double hostRmsSq = 0.0;

    // Sub-block cleanly in <= kMaxSubBlock (128) sample slices so oversized mono blocks never drop out
    // AND modulation/filter updates remain rock-solid regardless of host buffer size!
    for (int offset = 0; offset < numSamples; offset += kMaxSubBlock) {
        const int chunk = std::min(kMaxSubBlock, numSamples - offset);
        Transport tr = baseTr;
        if (tr.playing)
            tr.ppq = baseTr.ppq + static_cast<double>(offset) * beatsPerSample;

        float* leftPtr = baseL + offset;
        float* rightPtr = baseR != nullptr ? (baseR + offset) : monoScratchR_.data();
        if (baseR == nullptr)
            std::memcpy(monoScratchR_.data(), leftPtr, static_cast<std::size_t>(chunk) * sizeof(float));

        const float* chunkScL = scL != nullptr ? (scL + offset) : nullptr;
        const float* chunkScR = scR != nullptr ? (scR + offset) : nullptr;
        engine_.process(params, tr, leftPtr, rightPtr, chunk, chunkScL, chunkScR);

        const auto& chunkTel = engine_.telemetry();
        hostPeakL = std::max(hostPeakL, chunkTel.peakL);
        hostPeakR = std::max(hostPeakR, chunkTel.peakR);
        hostMaxGrDb = std::max(hostMaxGrDb, chunkTel.gainReductionDb);
        hostRmsSq += static_cast<double>(chunkTel.rms) * static_cast<double>(chunkTel.rms) * static_cast<double>(chunk);

        if (baseR == nullptr) {
            for (int i = 0; i < chunk; ++i)
                leftPtr[i] = 0.5f * (leftPtr[i] + rightPtr[i]);
        }
    }

    auto snap = engine_.telemetry();
    snap.peakL = hostPeakL;
    snap.peakR = hostPeakR;
    snap.gainReductionDb = hostMaxGrDb;
    snap.rms = static_cast<float>(std::sqrt(hostRmsSq / std::max(1.0, static_cast<double>(numSamples))));
    snap.sounding = snap.rms > 1.0e-4f || params.choice(ParamId::auditionLoop) != 0;
    atomicMax(meterPeakL_, hostPeakL);
    atomicMax(meterPeakR_, hostPeakR);
    atomicMax(meterGrDb_, hostMaxGrDb);
    telemetry_.publish(snap);
    liveTelemetry_.store(true, std::memory_order_release);
}

void PluginProcessor::triggerCaptureSculpt() {
    const Params p = values_.snapshot();
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    const double bpm = lastBpm_.load(std::memory_order_relaxed);
    const int bars = captureBarsCount(p);
    const int want = std::clamp(static_cast<int>(std::lround(static_cast<double>(bars) * 4.0 * (60.0 / bpm) * sr)), 512,
                                kMaxGiantFftSize);

    std::vector<float> capL, capR;
    bool hasSignal = false;
    if (engine_.copyCaptureRing(want, capL, capR)) {
        float peak = 0.0f;
        const std::size_t n = std::min(capL.size(), capR.size());
        for (std::size_t i = 0; i < n; ++i)
            peak = std::max(peak, std::max(std::abs(capL[i]), std::abs(capR[i])));
        hasSignal = peak > 1.0e-3f;
    }
    std::string lbl = std::to_string(bars) + "b Live";
    if (!hasSignal) {
        // Fallback to built-in breakbeat stem so Sculpt works immediately even before audio has flowed!
        const auto aud = static_cast<AuditionLoop>(p.choice(ParamId::auditionLoop));
        Engine::renderAuditionStem(aud != AuditionLoop::off ? aud : AuditionLoop::drumBreak, sr, bpm, want, capL, capR);
        lbl = std::to_string(bars) + "b Stem";
    }
    sculptStore.submitCapture(std::move(capL), std::move(capR), sr, bpm, bars,
                              static_cast<SculptMode>(p.choice(ParamId::sculptMode)), p[ParamId::delayWarp],
                              p[ParamId::echoRate], p[ParamId::sculptSpread], p[ParamId::sculptAmpWeight],
                              std::move(lbl));
    exporter.invalidate();
}

bool PluginProcessor::loadAudioFile(const juce::File& file) {
    const Params p = values_.snapshot();
    const bool ok = sculptStore.loadAudioFile(
        file, sampleRate_.load(std::memory_order_relaxed), fftSizeFor(p), lastBpm_.load(std::memory_order_relaxed),
        captureBarsCount(p), static_cast<SculptMode>(p.choice(ParamId::sculptMode)), p[ParamId::delayWarp],
        p[ParamId::echoRate], p[ParamId::sculptSpread], p[ParamId::sculptAmpWeight]);
    if (ok) {
        state.state.setProperty("ContinuumUserAudioPath", file.getFullPathName(), nullptr);
        state.state.setProperty("ContinuumUserAudioName", file.getFileNameWithoutExtension(), nullptr);
        exporter.invalidate();
    }
    return ok;
}

void PluginProcessor::clearUserAudio() {
    sculptStore.clearUserCorpus();
    state.state.removeProperty("ContinuumUserAudioPath", nullptr);
    state.state.removeProperty("ContinuumUserAudioName", nullptr);
    exporter.invalidate();
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    auto copy = state.copyState();
    if (auto xml = copy.createXml())
        copyXmlToBinary(*xml, destination);
}

void PluginProcessor::setStateInformation(const void* data, int size) {
    if (auto xml = getXmlFromBinary(data, size)) {
        if (xml->hasTagName(state.state.getType())) {
            auto tree = juce::ValueTree::fromXml(*xml);
            const juce::String audioPath = tree.hasProperty("ContinuumUserAudioPath")
                                               ? tree.getProperty("ContinuumUserAudioPath").toString()
                                               : juce::String{};
            const std::string restoredPreset = tree.hasProperty("ContinuumPresetName")
                                                   ? tree.getProperty("ContinuumPresetName").toString().toStdString()
                                                   : std::string{};

            suppressParamPrepare_.store(true, std::memory_order_release);
            state.replaceState(tree);
            suppressParamPrepare_.store(false, std::memory_order_release);

            curves.reloadFromState();
            matrix.reloadFromState();
            if (!restoredPreset.empty())
                presets.setCurrentName(restoredPreset, false);

            {
                const juce::ScopedLock sl(restoreLock_);
                pendingUserAudioPath_ = audioPath;
                pendingClearUserAudio_ = audioPath.isEmpty();
            }
            pendingPrepare_.store(true, std::memory_order_release);
            pendingStateRestore_.store(true, std::memory_order_release);

            // Service immediately when on the message thread or headless (no MessageManager);
            // when called from a host background thread (e.g., Reaper / pluginval), the 30 Hz Timer handles it safely!
            auto* mm = juce::MessageManager::getInstanceWithoutCreating();
            if (mm == nullptr || mm->isThisTheMessageThread())
                servicePendingTasks();
        }
    }
}

} // namespace cn

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new cn::PluginProcessor(); }
