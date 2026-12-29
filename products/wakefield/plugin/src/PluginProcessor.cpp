// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <hba/host/host_transport.h>
#include <hba/host/render_midi_block.h>

#include <algorithm>
#include <chrono>
#include <limits>
#include <thread>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace wk {

namespace {
const juce::String kQualityId{"quality"};
const juce::String kComputeModeId{"computeMode"};

void cleanInput(float* data, int count) noexcept {
    for (int i = 0; i < count; ++i)
        if (!std::isfinite(data[i]))
            data[i] = 0.0f;
}
} // namespace

void PluginProcessor::WavefieldWorker::prepare(int gridN, bool forceCpu, double sampleRate) {
    std::scoped_lock lock(gpuMutex_);
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    GpuComputeBackend* chosen = nullptr;
    if (!forceCpu) {
        if (!hwGpu_)
            hwGpu_ = createComputeBackend(false);
        chosen = hwGpu_.get();
    }
    if (!chosen || !chosen->prepare(gridN, kGpuBatchSize)) {
        if (!cpuGpu_)
            cpuGpu_ = createCpuComputeBackend();
        cpuGpu_->prepare(gridN, kGpuBatchSize);
        chosen = cpuGpu_.get();
        lastForceCpu_ = true;
    } else {
        lastForceCpu_ = forceCpu;
    }
    gpu_ = chosen;
    hasPrepared_ = true;
    publishedBatches_.store(0, std::memory_order_release);
    backendKind_.store(gpu_->kind(), std::memory_order_relaxed);
}

void PluginProcessor::WavefieldWorker::startWorker() {
#if JUCE_WINDOWS
    // JUCE's Windows realtime launch changes the host process priority. Its thread
    // entry also attaches to the UI input queue while the UI may be joining us.
    windowsThread_ = std::thread([this] {
        setCurrentThreadName(getThreadName());
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        run();
    });
#else
    const double batchMs = 1000.0 * static_cast<double>(kGpuBatchSize) / std::max(8000.0, sampleRate_);
    const auto rtOpts = juce::Thread::RealtimeOptions()
                            .withPriority(9)
                            .withPeriodMs(batchMs)
                            .withProcessingTimeMs(std::min(2.0, batchMs * 0.45))
                            .withMaximumProcessingTimeMs(batchMs * 0.90);
    if (!startRealtimeThread(rtOpts))
        startThread(juce::Thread::Priority::highest);
#endif
}

void PluginProcessor::WavefieldWorker::stopWorker() {
    cancel_.store(true, std::memory_order_release);
#if JUCE_WINDOWS
    notify();
    if (windowsThread_.joinable())
        windowsThread_.join();
#else
    stopThread(-1);
#endif
    cancel_.store(false, std::memory_order_release);
}

void PluginProcessor::WavefieldWorker::pumpOffline(Engine& engine) {
    std::scoped_lock lock(gpuMutex_);
    if (!gpu_)
        return;
    while (engine.fetchBatchJob(offlineJob_)) {
        gpu_->processBatch(offlineJob_);
        engine.publishBatchResult(offlineJob_);
    }
}

void PluginProcessor::WavefieldWorker::run() {
    int idleSpins = 0;
    while (!threadShouldExit() && !cancel_.load(std::memory_order_acquire)) {
        if (offline_.load(std::memory_order_acquire)) {
            wait(4);
            idleSpins = 0;
            continue;
        }
        bool didWork = false;
        {
            std::scoped_lock lock(gpuMutex_);
            if (gpu_ && !offline_.load(std::memory_order_acquire) && owner_.engine_.fetchBatchJob(workerJob_)) {
                const auto fetchTime = std::chrono::steady_clock::now();
                const double rate = sampleRate_;
                gpu_->processBatch(workerJob_, &cancel_);
                if (!cancel_.load(std::memory_order_relaxed) && workerJob_.seq == 0) {
                    const auto minLead = std::chrono::duration<double>(0.55 * static_cast<double>(kGpuBatchSize) /
                                                                       std::max(8000.0, rate));
                    while (!threadShouldExit() && !cancel_.load(std::memory_order_relaxed) &&
                           !offline_.load(std::memory_order_acquire) &&
                           std::chrono::steady_clock::now() - fetchTime < minLead) {
                        std::this_thread::sleep_for(std::chrono::microseconds(250));
                    }
                }
                if (!threadShouldExit() && !cancel_.load(std::memory_order_relaxed)) {
                    owner_.engine_.publishBatchResult(workerJob_);
                    publishedBatches_.fetch_add(1, std::memory_order_release);
                }
                didWork = true;
            }
        }
        if (didWork) {
            idleSpins = 0;
        } else if (idleSpins < 32) {
            ++idleSpins;
            std::this_thread::yield();
        } else {
            wait(1);
        }
    }
}

std::string PluginProcessor::WavefieldWorker::deviceName() const {
    std::scoped_lock lock(gpuMutex_);
    return gpu_ ? gpu_->deviceName() : std::string("CPU Reference");
}

PluginProcessor::PluginProcessor()
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state(*this, nullptr, "Wakefield", hba::host::makeParameterLayout(kParams)),
      curves(state, defaultModCurves(), juce::Identifier("WakefieldModCurves"), true), modulation(state),
      presets(state, curves, modulation), values_(state, kParams) {
    state.addParameterListener(kQualityId, this);
    state.addParameterListener(kComputeModeId, this);
}

PluginProcessor::~PluginProcessor() {
    stopUpdates();
    state.removeParameterListener(kQualityId, this);
    state.removeParameterListener(kComputeModeId, this);
    worker_.stopWorker();
}

double PluginProcessor::getTailLengthSeconds() const { return engine_.tailSeconds(values_.snapshot(), playedRoutes()); }

void PluginProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    blockSize_ = std::max(1, samplesPerBlock);
    const auto scratchSize = static_cast<std::size_t>(std::max(4096, blockSize_));
    monoScratchR_.assign(scratchSize, 0.0f);
    inScratchL_.assign(scratchSize, 0.0f);
    inScratchR_.assign(scratchSize, 0.0f);
    analysis.setSampleRate(sampleRate_);
    cpuLoad.prepare(sampleRate_);
    prepareEngine();
}

void PluginProcessor::prepareEngine() {
    learn_.resetWheel();
    worker_.stopWorker();
    const Params snap = values_.snapshot();
    const auto qIdx = static_cast<std::size_t>(renderQuality.played(snap.choice(ParamId::quality), isNonRealtime()));
    const int gridN = kGridSizes[std::min(qIdx, kGridSizes.size() - 1)];
    const bool forceCpu = snap.choice(ParamId::computeMode) == 1;

    worker_.prepare(gridN, forceCpu, sampleRate_);
    worker_.setOffline(isNonRealtime());
    engine_.prepare(sampleRate_, blockSize_, gridN);
    engine_.setBackendInfo(worker_.backendKind());
    engine_.setExecutionMode(isNonRealtime() ? ExecutionMode::externalPump : ExecutionMode::asyncWorker);
    engine_.setModCurves(curves.all());
    engine_.setRoutes(midiLearn().depths.prepared(modulation, audioRoutes_));
    dryDelay_.prepare(engine_.latencySamples(), sampleRate_);
    setLatencySamples(engine_.latencySamples());
    analysis.setLatency(engine_.latencySamples());
    worker_.startWorker();
    prepared_ = true;
}

void PluginProcessor::parameterChanged(const juce::String&, float) {
    if (!prepared_)
        return;
    if (const auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        mm != nullptr && mm->isThisTheMessageThread())
        handleAsyncUpdate();
    else
        triggerAsyncUpdate();
}

void PluginProcessor::handleAsyncUpdate() {
    if (!prepared_)
        return;
    const Params snap = values_.snapshot();
    const auto qIdx = static_cast<std::size_t>(renderQuality.played(snap.choice(ParamId::quality), isNonRealtime()));
    const int wantGridN = kGridSizes[std::min(qIdx, kGridSizes.size() - 1)];
    const bool wantForceCpu = snap.choice(ParamId::computeMode) == 1;
    if (wantGridN == engine_.gridN() && wantForceCpu == worker_.isForceCpu())
        return;
    suspendProcessing(true);
    prepareEngine();
    suspendProcessing(false);
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    return hba::host::isEffectLayoutSupported(layouts);
}

Transport PluginProcessor::readTransport(int numSamples) const {
    Transport transport;
    hba::host::readClockTransport(getPlayHead(), transport, sampleRate_, numSamples);
    return transport;
}

void PluginProcessor::handleMidi(const juce::MidiMessage& message) noexcept {
    struct Sink {
        Engine& engine;
        void onNoteOn(int note, float velocity) noexcept { engine.noteOn(note, velocity); }
        void onNoteOff(int note) noexcept { engine.noteOff(note); }
        void onPitchBend(float semitones) noexcept { engine.pitchBend(semitones); }
        void onPitchBendRange(float) noexcept {}
        void onModWheel(float norm01) noexcept { engine.setModWheel(norm01); }
        void onSustain(bool) noexcept {}
        void onTimbre(float norm01) noexcept { engine.setTimbre(norm01); }
        void onChannelPressure(float norm01) noexcept { engine.setAftertouch(norm01); }
        void onPolyAftertouch(int, float norm01) noexcept { engine.setAftertouch(norm01); }
        void onResetControllers() noexcept {
            engine.setModWheel(0.0f);
            engine.setTimbre(0.5f);
            engine.setAftertouch(0.0f);
            engine.pitchBend(0.0f);
        }
        void onAllNotesOff() noexcept { engine.allNotesOff(); }
    };
    midiParser_.process(message, Sink{engine_});
}

void PluginProcessor::reset() {
    learn_.resetWheel();
    engine_.reset();
}

void PluginProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    learn_.process(midi);
    Params params = values_.snapshot();
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());
    hba::host::takeMidi(midi, [&](const juce::MidiMessage& message) {
        if (!wheel.consume(message))
            handleMidi(message);
    });
    if (buffer.getNumSamples() <= 0 || buffer.getNumChannels() < 1)
        return;
    const int channels = hba::host::MonoInputWidener::widenMain(*this, buffer);
    for (int ch = 0; ch < channels; ++ch)
        cleanInput(buffer.getWritePointer(ch), buffer.getNumSamples());
    dryDelay_.playBypassed(buffer.getArrayOfWritePointers(), channels, buffer.getNumSamples());
    TelemetrySnapshot rest{};
    rest.sampleRate = static_cast<float>(sampleRate_);
    rest.gridN = engine_.gridN();
    rest.backend = worker_.backendKind();
    analysis.pushBypassed(buffer.getReadPointer(0), buffer.getReadPointer(channels - 1), buffer.getNumSamples(), rest);
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    juce::ScopedNoDenormals noDenormals;
    learn_.process(midi);

    Params params = values_.snapshot();
    if (curves.pull(audioCurves_))
        engine_.setModCurves(audioCurves_);
    if (midiLearn().depths.pull(modulation, audioRoutes_))
        engine_.setRoutes(audioRoutes_);
    auto wheel = learn_.wheel(params[macroParam(0)], audioRoutes_, ModSource::wheel);
    engine_.setModWheel(wheel.patch());

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() < 1) {
        hba::host::takeMidi(midi, [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });
        return;
    }
    const hba::host::MonoInputWidener input(*this, buffer);
    const int mainCh = input.channels();
    juce::AudioBuffer<float> mainBus(buffer.getArrayOfWritePointers(), mainCh, numSamples);
    const bool isMono = mainCh == 1;
    for (int ch = 0; ch < mainCh; ++ch)
        cleanInput(buffer.getWritePointer(ch), numSamples);

    const bool offline = isNonRealtime();
    worker_.setOffline(offline);
    engine_.setExecutionMode(offline ? ExecutionMode::externalPump : ExecutionMode::asyncWorker);
    if (offline)
        worker_.pumpOffline(engine_);

    const bool recalled = recallPending_.exchange(false, std::memory_order_acquire);
    if (input.advance(dryDelay_) || recalled)
        engine_.clearAudio();

    const Transport blockStart = readTransport(numSamples);
    const double quartersPerSample = blockStart.bpm / 60.0 / sampleRate_;
    const int maxChunk = static_cast<int>(std::min(
        {static_cast<std::size_t>(kGpuBatchSize), monoScratchR_.size(), inScratchL_.size(), inScratchR_.size()}));
    if (maxChunk <= 0) {
        buffer.clear();
        midi.clear();
        return;
    }

    float grDb = 0.0f, inL = 0.0f, inR = 0.0f, outL = 0.0f, outR = 0.0f;
    hba::host::renderMidiBlock(
        mainBus, midi, monoScratchR_, maxChunk,
        [&](int offset, int count, float* left, float* right) {
            const auto [scLeft, scRight] = input.widen(offset, count, left, right, monoScratchR_);
            cleanInput(left, count);
            cleanInput(right, count);
            std::copy_n(left, count, inScratchL_.data());
            std::copy_n(right, count, inScratchR_.data());
            Transport transport = blockStart;
            transport.ppq += quartersPerSample * offset;
            engine_.process(params, transport, left, right, count, scLeft, scRight);
            if (offline)
                worker_.pumpOffline(engine_);
            dryDelay_.blend(offset, count, left, right);
            const TelemetrySnapshot& sliceMeters = engine_.telemetry();
            grDb = std::max(grDb, sliceMeters.gainReductionDb);
            inL = std::max(inL, sliceMeters.inPeakL);
            inR = std::max(inR, sliceMeters.inPeakR);
            for (int i = 0; i < count; ++i) {
                outL = std::max(outL, std::abs(left[i]));
                outR = std::max(outR, std::abs(right[i]));
            }
            if (isMono)
                for (int i = 0; i < count; ++i)
                    left[i] = right[i] = 0.5f * (left[i] + right[i]);
            analysis.push(inScratchL_.data(), inScratchR_.data(), left, right, count);
        },
        [&](const juce::MidiMessage& message) {
            if (!wheel.consume(message))
                handleMidi(message);
        });
    midi.clear();

    TelemetrySnapshot snapshot = engine_.telemetry();
    snapshot.gainReductionDb = grDb;
    snapshot.inPeakL = inL;
    snapshot.inPeakR = inR;
    snapshot.outPeakL = outL;
    snapshot.outPeakR = outR;
    analysis.setTelemetry(snapshot);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }

void PluginProcessor::getStateInformation(juce::MemoryBlock& destination) {
    writeSession(state.copyState(), destination);
}

bool PluginProcessor::restoreSession(const void* data, int size) {
    auto session = readSession(data, size);
    if (!session.isValid())
        return false;
    state.replaceState(session);
    learn_.restore(session);
    curves.reloadFromState();
    modulation.reloadFromState();
    recallPending_.store(true, std::memory_order_release);
    return true;
}

} // namespace wk

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new wk::PluginProcessor(); }
