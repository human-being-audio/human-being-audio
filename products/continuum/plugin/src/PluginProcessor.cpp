// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace cn {

namespace {
const juce::String kQualityId{"quality"};
const juce::Identifier kCapturePath{"ContinuumCapturePath"};
const juce::Identifier kCaptureName{"ContinuumCaptureName"};
const juce::Identifier kCaptureBpm{"ContinuumCaptureBpm"};
const juce::Identifier kCaptureBars{"ContinuumCaptureBars"};
const juce::Identifier kCaptureStem{"ContinuumCaptureStem"};

// The samples a capture of `bars` holds at `bpm`.
int captureSamples(int bars, double bpm, double sampleRate) {
    return std::clamp(static_cast<int>(std::lround(static_cast<double>(bars) * 4.0 * (60.0 / bpm) * sampleRate)), 512,
                      kMaxGiantFftSize);
}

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
    // The first preset may auto-capture, which reaches exporter and members declared after presets: apply it
    // once every member exists.
    presets.load(0);
    state.addParameterListener(kQualityId, this);

    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(30);
}

PluginProcessor::~PluginProcessor() {
    stopTimer();
    state.removeParameterListener(kQualityId, this);
}

double PluginProcessor::getTailLengthSeconds() const {
    return engine_.tailSeconds(values_.snapshot(), matrix.routes(), sculptStore.state() != ui::SculptState::idle);
}

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    widener_.prepare(samplesPerBlock);
    const double sr = sampleRate > 8000.0 ? sampleRate : 48000.0;
    sampleRate_.store(sr, std::memory_order_relaxed);
    blockSize_ = std::max(1, samplesPerBlock);
    standalonePpq_ = 0.0;
    midiParser_.reset(2.0f);
    cpuLoad.prepare(sr);
    prepareEngine();
}

void PluginProcessor::prepareEngine(bool rebuildUserAudio) {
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
    if (rebuildUserAudio)
        sculptStore.rebuildUserAudioForFft(engine_.fftSize(), sr);
}

void PluginProcessor::parameterChanged(const juce::String& id, float) {
    // STRICTLY ATOMIC-ONLY: JUCE can call parameterChanged() synchronously on the real-time audio thread!
    // Never allocate, lock, or call triggerAsyncUpdate() here; the 30 Hz message-thread Timer polls these flags.
    if (id == kQualityId) {
        if (!suppressParamPrepare_.load(std::memory_order_acquire))
            pendingPrepare_.store(true, std::memory_order_release);
    }
}

void PluginProcessor::timerCallback() { servicePendingTasks(); }

void PluginProcessor::servicePendingTasks() {
    const bool restorePending = pendingStateRestore_.load(std::memory_order_acquire);
    if (pendingPrepare_.exchange(false, std::memory_order_acq_rel)) {
        suspendProcessing(true);
        prepareEngine(!restorePending);
        suspendProcessing(false);
        exporter.invalidate();
    }
    if (pendingStateRestore_.exchange(false, std::memory_order_acq_rel)) {
        juce::String audioPath;
        CaptureRef capture;
        bool clearAudio = false;
        {
            const juce::ScopedLock sl(restoreLock_);
            audioPath = pendingUserAudioPath_;
            capture = pendingCapture_;
            clearAudio = pendingClearUserAudio_;
            pendingUserAudioPath_.clear();
            pendingCapture_ = {};
            pendingClearUserAudio_ = false;
        }
        history = {}; // undo and A/B belong to the session that was replaced
        exporter.invalidate();
        if (clearAudio) {
            sculptStore.clearUserCorpus();
            sculptStore.clearSculpt();
        } else if (audioPath.isNotEmpty()) {
            const juce::File f(audioPath);
            if (!f.existsAsFile() || !loadAudioFile(f)) {
                sculptStore.clearUserCorpus();
                sculptStore.clearSculpt();
            }
        }
        // A sculpture captured from the input comes back from the WAV written at capture; one captured from a
        // built-in stem comes back by rendering the stem again.
        if (capture.path.isNotEmpty() || capture.stem >= 0)
            restoreCapture(capture);
    }
    // Re-render the sculpture when what it is baked from moves: a Sculpt parameter, a macro routed to one, or the
    // route itself. One render at a time: a new request would cancel the running one, so during a macro sweep a
    // sculpture lands as each render finishes instead of none landing until the sweep stops.
    const SculptBake bake = currentBake();
    if (!bake.sameAs(lastBake_) && sculptStore.state() != ui::SculptState::sculpting) {
        sculptStore.requestResculpt(bake.mode, bake.delayWarp, bake.echoRate, bake.sculptSpread, bake.sculptAmpWeight);
        lastBake_ = bake;
        exporter.invalidate();
    }
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isEffectLayoutSupported(layouts);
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
        void onResetControllers() noexcept {
            engine.setPitchBend(0.0f);
            engine.setModWheel(0.0f);
            engine.setAftertouch(0.0f);
            engine.allNotesOff();
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };
    midiParser_.process(message, Sink{engine_});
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

    for (const auto event : midi)
        if (event.numBytes <= 3)
            handleMidi(event.getMessage());
    midi.clear();

    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (matrix.pull(audioRoutes_))
        engine_.setRoutes(audioRoutes_);

    // The sidechain (input bus 1), and a mono track on a stereo output played on both sides.
    const float* scL = nullptr;
    const float* scR = nullptr;
    const int mainCh = std::min(widener_.widen(*this, buffer, scL, scR), 2);
    if (mainCh <= 0)
        return;
    advanceDryDelay(buffer, mainCh, false);
    const Params params = values_.snapshot();
    const Transport baseTr = readTransport(numSamples);
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    const double beatsPerSample = (std::clamp(baseTr.bpm, 40.0, 260.0) / 60.0) / std::max(sr, 8000.0);

    float* baseL = buffer.getWritePointer(0);
    float* baseR = mainCh > 1 ? buffer.getWritePointer(1) : nullptr;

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
    const int want = captureSamples(bars, bpm, sr);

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
    int stem = -1;
    if (!hasSignal) {
        // Fallback to built-in breakbeat stem so Sculpt works immediately even before audio has flowed!
        const auto aud = static_cast<AuditionLoop>(p.choice(ParamId::auditionLoop));
        const auto loop = aud != AuditionLoop::off ? aud : AuditionLoop::drumBreak;
        Engine::renderAuditionStem(loop, sr, bpm, want, capL, capR);
        lbl = std::to_string(bars) + "b Stem";
        stem = static_cast<int>(loop);
    }
    lastBake_ = currentBake();
    // Live audio is kept as a WAV, written here before the session refers to it: a session saved, or the plug-in
    // closed, while the worker is still busy then finds it. The built-in stem is rendered again on restore, so it
    // writes no file. If the write fails the session keeps no path, and a reopened session has no sculpture.
    juce::String path;
    if (stem < 0) {
        const auto file = SculptStore::captureFileFor(capL, capR, sr, lbl);
        if (SculptStore::saveCapture(file, capL, capR, sr))
            path = file.getFullPathName();
    }
    rememberCapture({path, juce::String(lbl), bpm, bars, stem});
    sculptStore.submitCapture(std::move(capL), std::move(capR), sr, bpm, bars, lastBake_.mode, lastBake_.delayWarp,
                              lastBake_.echoRate, lastBake_.sculptSpread, lastBake_.sculptAmpWeight, std::move(lbl));
    exporter.invalidate();
}

PluginProcessor::CaptureRef PluginProcessor::captureRefIn(const juce::ValueTree& tree) {
    const double bpm = tree.getProperty(kCaptureBpm, 172.0);
    const int stem = tree.getProperty(kCaptureStem, -1);
    return {tree.getProperty(kCapturePath).toString(), tree.getProperty(kCaptureName).toString(),
            std::isfinite(bpm) && bpm > 0.0 ? bpm : 172.0, tree.getProperty(kCaptureBars, 2),
            stem < 0 ? -1
                     : std::clamp(stem, static_cast<int>(AuditionLoop::neuroBass),
                                  static_cast<int>(AuditionLoop::pluckArp))};
}

void PluginProcessor::rememberCapture(const CaptureRef& capture) {
    state.state.setProperty(kCapturePath, capture.path, nullptr);
    state.state.setProperty(kCaptureName, capture.name, nullptr);
    state.state.setProperty(kCaptureBpm, capture.bpm, nullptr);
    state.state.setProperty(kCaptureBars, capture.bars, nullptr);
    state.state.setProperty(kCaptureStem, capture.stem, nullptr);
}

void PluginProcessor::forgetCapture() {
    for (const auto& id : {kCapturePath, kCaptureName, kCaptureBpm, kCaptureBars, kCaptureStem})
        state.state.removeProperty(id, nullptr);
}

bool PluginProcessor::restoreCapture(const CaptureRef& capture) {
    const SculptBake bake = currentBake();
    const double sr = sampleRate_.load(std::memory_order_relaxed);
    if (capture.stem >= 0) {
        std::vector<float> stemL, stemR;
        Engine::renderAuditionStem(static_cast<AuditionLoop>(capture.stem), sr, capture.bpm,
                                   captureSamples(capture.bars, capture.bpm, sr), stemL, stemR);
        sculptStore.submitCapture(std::move(stemL), std::move(stemR), sr, capture.bpm, capture.bars, bake.mode,
                                  bake.delayWarp, bake.echoRate, bake.sculptSpread, bake.sculptAmpWeight,
                                  capture.name.toStdString());
    } else if (!juce::File::isAbsolutePath(capture.path) ||
               !sculptStore.loadCapture(juce::File(capture.path), sr, capture.bpm, capture.bars, bake.mode,
                                        bake.delayWarp, bake.echoRate, bake.sculptSpread, bake.sculptAmpWeight,
                                        capture.name.toStdString())) {
        return false;
    }
    lastBake_ = bake;
    rememberCapture(capture);
    exporter.invalidate();
    return true;
}

bool PluginProcessor::loadAudioFile(const juce::File& file) {
    const Params p = values_.snapshot();
    const SculptBake bake = currentBake();
    const bool ok = sculptStore.loadAudioFile(file, sampleRate_.load(std::memory_order_relaxed), fftSizeFor(p),
                                              lastBpm_.load(std::memory_order_relaxed), captureBarsCount(p), bake.mode,
                                              bake.delayWarp, bake.echoRate, bake.sculptSpread, bake.sculptAmpWeight);
    if (ok) {
        lastBake_ = bake;
        state.state.setProperty("ContinuumUserAudioPath", file.getFullPathName(), nullptr);
        state.state.setProperty("ContinuumUserAudioName", file.getFileNameWithoutExtension(), nullptr);
        forgetCapture(); // the sculpture is the file's now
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
    learn_.save(copy);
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
            const CaptureRef capture = captureRefIn(tree);

            suppressParamPrepare_.store(true, std::memory_order_release);
            state.replaceState(tree);
            learn_.restore(tree);
            suppressParamPrepare_.store(false, std::memory_order_release);

            curves.reloadFromState();
            matrix.reloadFromState();
            if (!restoredPreset.empty())
                presets.setCurrentName(restoredPreset, false);

            {
                const juce::ScopedLock sl(restoreLock_);
                pendingUserAudioPath_ = audioPath;
                pendingCapture_ = capture;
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
