// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"

#include "HostSync.h"

#include <hba/host/parameters.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <thread>

namespace {
using livecut::engine::Settings;
using P = lc::ParamId;

// Sessions this version saves carry it; one without it was saved by Livecut Redux 2.1 or earlier, whose parameters
// were other ones, in other units.
const juce::Identifier kStateVersion{"livecutState"};
constexpr int kStateVersionValue = 3;

const juce::String kModeId{"mode"};
const juce::String kSpectralId{"spectral"};

class AdoptCallbackLock {
  public:
    explicit AdoptCallbackLock(const juce::CriticalSection& entered) : lock(entered) {}
    ~AdoptCallbackLock() { lock.exit(); }
    AdoptCallbackLock(const AdoptCallbackLock&) = delete;
    AdoptCallbackLock& operator=(const AdoptCallbackLock&) = delete;

  private:
    const juce::CriticalSection& lock;
};

float peakOf(const float* samples, int count) {
    float peak = 0.0f;
    for (int i = 0; i < count; ++i)
        peak = std::max(peak, std::abs(samples[i]));
    return peak;
}
} // namespace

LivecutAudioProcessor::LivecutAudioProcessor(livecut::spectral::TestHooks* hooks)
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "Livecut", livecut::createParameterLayout()),
      curves(parameters, lc::defaultModCurves(), juce::Identifier("LivecutModCurves"), true), modulation(parameters),
      presets(parameters, curves, modulation), reader(parameters), spectralTestHooks(hooks) {
    parameters.state.setProperty(kStateVersion, kStateVersionValue, nullptr);
    // A new instance plays the preset it shows.
    if (const int index = presets.indexOf(livecut::Presets::defaultName); index >= 0)
        presets.load(index);
    parameters.addParameterListener(kModeId, this);
    parameters.addParameterListener(kSpectralId, this);
    startTimer(100);
}

void LivecutAudioProcessor::enterReplacementLock() {
    // Lifecycle only. A retry must cancel the latest published worker, rather
    // than wait behind an offline callback using a newer uncancelled worker.
    for (;;) {
        std::shared_ptr<const livecut::spectral::StopHandle> stop;
        {
            const std::lock_guard lock(stopHandleMutex);
            stop = activeStopPublication;
        }
        if (stop)
            stop->requestStop();
        if (getCallbackLock().tryEnter())
            return;
        std::this_thread::yield();
    }
}

bool LivecutAudioProcessor::enterCurrentOperation(std::uint64_t operation) {
    while (configurationGeneration.load(std::memory_order_acquire) == operation) {
        if (getCallbackLock().tryEnter())
            return true;
        std::this_thread::yield();
    }
    return false;
}

void LivecutAudioProcessor::publishStopHandle() {
    const std::lock_guard lock(stopHandleMutex);
    activeStopPublication = stream ? stream->stopPublication : std::shared_ptr<const livecut::spectral::StopHandle>{};
}

LivecutAudioProcessor::~LivecutAudioProcessor() {
    stopTimer();
    parameters.removeParameterListener(kModeId, this);
    parameters.removeParameterListener(kSpectralId, this);
    std::unique_ptr<livecut::StreamResources> retired;
    enterReplacementLock();
    {
        const AdoptCallbackLock guard(getCallbackLock());
        retired = std::move(stream);
        publishStopHandle();
    }
    retired.reset();
}

void LivecutAudioProcessor::resetPlayState(lc::Play play, double sampleRate) {
    gate.prepare(sampleRate);
    alwaysEntryGain = 1.0f;
    alwaysEntryStep = 1.0f / static_cast<float>(std::max(1L, std::lround(.005 * sampleRate)));
    renderPlay = play;
    gateGain = play == lc::Play::held ? 0.0f : 1.0f;
    midiNotes = {};
}

void LivecutAudioProcessor::prepareToPlay(double sampleRate, int) {
    std::unique_ptr<livecut::StreamResources> retired;
    std::uint64_t operation;
    enterReplacementLock();
    {
        const AdoptCallbackLock guard(getCallbackLock());
        suspendProcessing(true);
        operation = ++configurationGeneration;
        observedTransport = AudioObservation::unknown;
        retired = std::move(stream);
        publishStopHandle();
        processingSampleRate = sampleRate;
        preparationFailed = false;
        publishedModeState = ModeState::unprepared;
    }
    retired.reset(); // no heavy destruction under our callback guard
    try {
        const auto params = reader.read();
        const auto settings = livecut::engine::settingsFrom(params);
        auto prepared = std::make_unique<livecut::StreamResources>(sampleRate, settings.requestedMode,
                                                                   settings.requestedSpectral, spectralTestHooks);
        livecut::engine::WetHold preparedHold;
        preparedHold.prepare(sampleRate);
        auto preparedCapture = livecut::PhraseCapture::prepareStorage(sampleRate);
        livecut::PhraseCapture::Prepared retiredCapture;
        const auto preparedRoutes = modulation.routes();
        const auto preparedCurves = curves.all();
        if (!enterCurrentOperation(operation))
            return;
        {
            const AdoptCallbackLock guard(getCallbackLock());
            if (configurationGeneration != operation)
                return;
            const auto play = static_cast<lc::Play>(params.choice(P::play));
            resetPlayState(play, sampleRate);
            prepared->cutter.setIdle(play == lc::Play::held);
            prepared->cutter.setBlockSettingsSource(&runtime);
            runtime.prepare(sampleRate);
            audioRoutes = preparedRoutes;
            audioCurves = preparedCurves;
            waves.clear();
            renderSettings = settings; // a first context never counts as a Play switch
            preparedHold.request(settings.hold);
            std::swap(wetHold, preparedHold);
            retiredCapture = capture.rolling().installPrepared(std::move(preparedCapture));
            mixer.prepare(sampleRate, settings.wet, settings.outputTrimDb, settings.subAnchorHz, settings.limiter);
            midiWheel = midiPressure = midiSlide = 0.0f;
            spectralMix.reset(sampleRate, 0.002);
            spectralMix.setCurrentAndTargetValue(settings.spectralMix);
            processingRunning = false;
            standalonePpq = 0.0;
            haveDelayedDisplay = false;
            renderedPosition = 0.0;
            renderedPhrase = publishedPhrase = previousPhraseNumber = completedPhraseNumber = 0;
            framesSincePublish = 0;
            stream = std::move(prepared);
            publishStopHandle();
            publishSpectralConfiguration();
            declaredLatency = stream->latency;
            publishTransformDisplay();
            ++configurationGeneration;
            display.hold = wetHold.state();
            display.status = livecut::DisplayState::Status::waitingForHost;
        }
    } catch (const std::exception&) {
        if (!enterCurrentOperation(operation))
            return;
        const AdoptCallbackLock guard(getCallbackLock());
        if (configurationGeneration != operation)
            return;
        preparationFailed = true;
        declaredLatency = 0;
        capture.rolling().interrupt();
        wetHold.interrupt();
        display.hold = wetHold.state();
        display.status = livecut::DisplayState::Status::preparationError;
        publishedModeState = ModeState::error;
    }
    reconcileLatency();
}

void LivecutAudioProcessor::releaseResources() {
    std::unique_ptr<livecut::StreamResources> retired;
    enterReplacementLock();
    {
        const AdoptCallbackLock guard(getCallbackLock());
        suspendProcessing(true);
        ++configurationGeneration;
        retired = std::move(stream);
        publishStopHandle();
        capture.rolling().interrupt();
        wetHold.interrupt();
        haveDelayedDisplay = false;
        display.hold = wetHold.state();
        observedTransport = AudioObservation::unknown;
        preparationFailed = false;
        publishedModeState = ModeState::unprepared;
    }
    retired.reset();
    // Deactivation discards PCM, retaining the complete declared L0+Ds contract.
    reconcileLatency();
}

void LivecutAudioProcessor::reconcileLatency() {
    // Claim setter ownership under the guard, then call listeners off-guard.
    // Reentrant/concurrent lifecycle calls return pending instead of invoking
    // another setter while the owner is inside a host notification.
    for (int attempt = 0; attempt < 2; ++attempt) {
        std::uint64_t generation;
        int desired;
        {
            const juce::ScopedTryLock guard(getCallbackLock());
            if (!guard.isLocked()) {
                applyPending = true;
                publishedModeState = ModeState::pendingHostChange;
                return;
            }
            if (latencyUpdateInProgress) {
                applyPending = true;
                publishedModeState = ModeState::pendingHostChange;
                return;
            }
            latencyUpdateInProgress = true;
            generation = configurationGeneration;
            desired = declaredLatency;
        }
        if (getLatencySamples() != desired)
            setLatencySamples(desired);
        {
            const juce::ScopedTryLock guard(getCallbackLock());
            if (!guard.isLocked()) {
                // This setter has returned and remains the sole owner until
                // this release. Leave reconciliation for a later safe attempt.
                applyPending = true;
                publishedModeState = ModeState::pendingHostChange;
                latencyUpdateInProgress.store(false, std::memory_order_release);
                return;
            }
            latencyUpdateInProgress = false;
            if (generation != configurationGeneration)
                continue;
            if (getLatencySamples() != desired)
                continue;
            publishedLatency.store(desired, std::memory_order_release);
            publishedGeneration = configurationGeneration;
            if (stream != nullptr) {
                publishedMode.store(stream->mode, std::memory_order_release);
                publishedSpectral.store(stream->spectralEnabled, std::memory_order_release);
                publishedModeState = ModeState::active;
                const auto requested = livecut::engine::settingsFrom(reader.read());
                applyPending =
                    requested.requestedMode != stream->mode || requested.requestedSpectral != stream->spectralEnabled;
            } else {
                publishedModeState = preparationFailed ? ModeState::error : ModeState::unprepared;
                applyPending = false;
            }
            suspendProcessing(false); // null resources deliberately produce gated output
            return;
        }
    }
    applyPending = true;
    publishedModeState = ModeState::pendingHostChange;
}

void LivecutAudioProcessor::applyRequestedMode() {
    applyPending = true;
    const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
    if (messages != nullptr && messages->isThisTheMessageThread())
        tryApplyMode();
}

void LivecutAudioProcessor::parameterChanged(const juce::String&, float) {
    // Mode or Spectral, from the editor or the host (any thread): the timer applies it once the host stops. A preset
    // load or a session restore asks at once (applyRequestedMode).
    applyPending.store(true, std::memory_order_release);
}

void LivecutAudioProcessor::timerCallback() {
    if (applyPending.load(std::memory_order_acquire))
        tryApplyMode();
}

void LivecutAudioProcessor::tryApplyMode() {
    const auto requested = livecut::engine::settingsFrom(reader.read());
    double rate = 0.0;
    std::uint64_t generation = 0;
    bool reconcile = false;
    {
        const juce::ScopedTryLock guard(getCallbackLock());
        if (!guard.isLocked())
            return;
        if (latencyUpdateInProgress)
            return; // the setter owner must publish or leave reconciliation pending
        // Configuration coherence precedes EVERY mode-choice eligibility return,
        // including null/error resources and unavailable transport evidence.
        reconcile = publishedGeneration != configurationGeneration;
        if (!reconcile) {
            if (stream == nullptr) {
                publishedModeState = preparationFailed ? ModeState::error : ModeState::unprepared;
                applyPending = false; // a future prepare applies the persisted request
                return;
            }
            if (stream->mode == requested.requestedMode && stream->spectralEnabled == requested.requestedSpectral &&
                !stream->fault && (!stream->spectral || stream->spectral->fault() == livecut::spectral::Fault::none)) {
                publishedModeState = ModeState::active;
                applyPending = false;
                return;
            }
            if (wrapperType != wrapperType_Standalone) {
                const auto observation = observedTransport.load(std::memory_order_acquire);
                if (observation != AudioObservation::stopped) {
                    publishedModeState = observation == AudioObservation::playing ? ModeState::pendingPlaying
                                                                                  : ModeState::pendingObservation;
                    return;
                }
            }
            generation = configurationGeneration;
            rate = processingSampleRate;
        }
    }
    if (reconcile) {
        reconcileLatency();
        return;
    }
    const auto stillRequested = [this, &requested] {
        const auto now = livecut::engine::settingsFrom(reader.read());
        return now.requestedMode == requested.requestedMode && now.requestedSpectral == requested.requestedSpectral;
    };
    std::unique_ptr<livecut::StreamResources> prepared;
    try {
        prepared = std::make_unique<livecut::StreamResources>(rate, requested.requestedMode,
                                                              requested.requestedSpectral, spectralTestHooks);
    } catch (const std::exception&) {
        const juce::ScopedTryLock guard(getCallbackLock());
        if (!guard.isLocked())
            return;
        if (generation != configurationGeneration)
            return; // obsolete work cannot publish over the current generation
        if (!stillRequested()) {
            applyPending = true;
            publishedModeState = ModeState::pendingHostChange;
            return;
        }
        publishedModeState = ModeState::error;
        applyPending = false;
        return;
    }
    std::unique_ptr<livecut::StreamResources> retired;
    {
        const juce::ScopedTryLock guard(getCallbackLock());
        if (!guard.isLocked())
            return;
        if (generation != configurationGeneration)
            return; // the newer lifecycle owns both its state and retry flag
        if (publishedGeneration != configurationGeneration || !juce::exactlyEqual(rate, processingSampleRate) ||
            !stillRequested()) {
            applyPending = true;
            publishedModeState = ModeState::pendingHostChange;
            return; // stale prebuild freed after this guard
        }
        if (wrapperType != wrapperType_Standalone) {
            const auto observation = observedTransport.load(std::memory_order_acquire);
            if (observation != AudioObservation::stopped) {
                publishedModeState = observation == AudioObservation::playing ? ModeState::pendingPlaying
                                                                              : ModeState::pendingObservation;
                return;
            }
        }
        suspendProcessing(true);
        if (stream->spectral)
            stream->spectral->requestStop();
        retired = std::move(stream);
        stream = std::move(prepared);
        publishStopHandle();
        publishSpectralConfiguration();
        haveDelayedDisplay = false;
        declaredLatency = stream->latency;
        publishTransformDisplay();
        ++configurationGeneration;
        observedTransport = AudioObservation::unknown;
        capture.rolling().interrupt();
        wetHold.interrupt();
        const auto params = reader.read();
        const auto play = static_cast<lc::Play>(params.choice(P::play));
        resetPlayState(play, rate);
        stream->cutter.setIdle(play == lc::Play::held);
        stream->cutter.setBlockSettingsSource(&runtime);
        runtime.prepare(rate);
        waves.clear();
        renderSettings = livecut::engine::settingsFrom(params);
        wetHold.request(renderSettings.hold);
        mixer.prepare(rate, renderSettings.wet, renderSettings.outputTrimDb, renderSettings.subAnchorHz,
                      renderSettings.limiter);
        spectralMix.reset(rate, 0.002);
        spectralMix.setCurrentAndTargetValue(renderSettings.spectralMix);
        processingRunning = false;
        renderedPosition = 0.0;
        renderedPhrase = publishedPhrase = previousPhraseNumber = completedPhraseNumber = 0;
        display.hold = wetHold.state();
    }
    retired.reset();
    reconcileLatency();
}

void LivecutAudioProcessor::observeTransport() {
    const auto* head = getPlayHead();
    const auto info = head != nullptr ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
    observeTransport(info);
}

void LivecutAudioProcessor::observeTransport(const juce::Optional<juce::AudioPlayHead::PositionInfo>& info) {
    observedTransport.store(!info                  ? AudioObservation::unknown
                            : info->getIsPlaying() ? AudioObservation::playing
                                                   : AudioObservation::stopped,
                            std::memory_order_release);
}

bool LivecutAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    // Supports Stereo->Stereo and Mono->Stereo (input duplicated to stereo before panning/cutting).
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() &&
           (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
}

void LivecutAudioProcessor::handleMidiInput(const juce::MidiBuffer& midi) {
    // Any note held holds Cut (Play: Held); CC1 is the Wheel, CC74 Slide (0 at 64) and channel pressure Pressure.
    for (const auto meta : midi) {
        if (meta.numBytes <= 0 || meta.numBytes > 3)
            continue;
        const auto msg = meta.getMessage();
        if (msg.isNoteOn()) {
            const auto note = static_cast<unsigned>(msg.getNoteNumber()) & 127u;
            midiNotes[note / 64u] |= std::uint64_t{1} << (note % 64u);
            midiPressed = true; // a note on and off inside one buffer still holds Cut for that buffer
        } else if (msg.isNoteOff()) {
            const auto note = static_cast<unsigned>(msg.getNoteNumber()) & 127u;
            midiNotes[note / 64u] &= ~(std::uint64_t{1} << (note % 64u));
        } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
            midiNotes = {};
        } else if (msg.isResetAllControllers()) {
            midiWheel = midiPressure = midiSlide = 0.0f;
        } else if (msg.isController()) {
            const auto value = static_cast<float>(msg.getControllerValue());
            if (msg.getControllerNumber() == 1)
                midiWheel = value / 127.0f;
            else if (msg.getControllerNumber() == 74)
                midiSlide = std::clamp((value - 64.0f) / 63.0f, -1.0f, 1.0f);
        } else if (msg.isChannelPressure()) {
            midiPressure = static_cast<float>(msg.getChannelPressureValue()) / 127.0f;
        }
    }
}

void LivecutAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    handleMidiInput(midi);
    process(buffer, false);
}

void LivecutAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    handleMidiInput(midi);
    // Keep Live's original host bypass contract. Studio always advances its
    // physical/analysis/render clocks, selecting unity delayed raw at the end.
    if (isSuspended() || stream == nullptr) {
        buffer.clear();
        return;
    }
    if (stream->mode == livecut::ProcessingMode::studio || stream->spectralEnabled)
        process(buffer, true);
    else if (buffer.getNumSamples() > 0)
        observeTransport();
}

void LivecutAudioProcessor::failStream() {
    stream->fault = true;
    capture.rolling().interrupt();
    wetHold.interrupt();
    display.hold = wetHold.state();
    if (stream->spectral)
        display.spectralFault = stream->spectral->fault();
    display.status = livecut::DisplayState::Status::streamError;
}

void LivecutAudioProcessor::passDelayedRaw(float* left, float* right, int first, int frames) noexcept HBA_NONBLOCKING {
    // The host still compensates the declared L0+Ds, so this is the raw input
    // from exactly that long ago, as bypass would play it. History keeps
    // ingesting; audio not yet (or no longer) retained is silence, never the
    // undelayed input. A null right channel is a mono buffer.
    auto& resources = *stream;
    auto ingesting = true;
    for (int i = first; i < frames; ++i) {
        const auto inLeft = std::isfinite(left[i]) ? left[i] : 0.0f;
        const auto inRight = right == nullptr ? inLeft : (std::isfinite(right[i]) ? right[i] : 0.0f);
        ingesting = ingesting && resources.cutter.ingestInputFrame(resources.inputFrame, {inLeft, inRight});
        std::optional<livecut::engine::StereoFrame> delayed;
        if (ingesting)
            delayed = resources.cutter.rawInputFrame(resources.inputFrame++ - resources.latency);
        left[i] = delayed ? delayed->left : 0.0f;
        if (right != nullptr)
            right[i] = delayed ? delayed->right : 0.0f;
    }
}

void LivecutAudioProcessor::beginRenderBlock(const livecut::RenderContext& context, std::int64_t renderFrame,
                                             bool newEpoch) {
    auto& resources = *stream;
    auto& cutter = resources.cutter;
    const auto& in = context.inputs;
    const auto play = static_cast<lc::Play>(in.params.choice(P::play));
    if (play == lc::Play::held) {
        const auto fromAlways = renderPlay == lc::Play::always;
        if (newEpoch || !context.running || (fromAlways && !cutter.isCutting())) {
            // Closed and idle; a latched Cut reopens the gate on the first sample.
            gate.resync();
            gateGain = 0.0f;
            cutter.setIdle(true);
        } else if (fromAlways) {
            // Always was mid-cut: let go like a lifted finger rather than cut to the input.
            gate.arm();
            gateGain = 1.0f;
        }
    } else {
        // From Held, Always's cuts fade in over the input rather than cut to it.
        if (newEpoch || !context.running)
            alwaysEntryGain = 1.0f;
        else if (renderPlay == lc::Play::held)
            alwaysEntryGain = cutter.isCutting() ? gateGain : 0.0f;
        cutter.setIdle(false);
        gateGain = 1.0f;
    }
    renderPlay = play;
    processingBeatsPerSample = context.timing.bpm / 60.0 / processingSampleRate;
    processingBeatsPerBar = context.timing.beatsPerBar;
    processingBpm = context.timing.bpm;
    display.bpm = context.timing.bpm;
    display.beatsPerBar = context.timing.beatsPerBar;
    if (!resources.spectral && context.resetHold)
        wetHold.interrupt();

    // The modulation is clocked where the Cutter renders: Studio's half second late, at the context's own place.
    cutter.setBlockSettingsSource(&runtime);
    runtime.setParams(in.params);
    runtime.setPerformance(in.wheel, in.pressure, in.slide);
    runtime.setRoutes(resources.rendering->patch.routes);
    runtime.setCurves(resources.rendering->patch.curves);
    runtime.beginBlock({context.ppq, context.position, context.timing, renderFrame}, cutter);
    applyRenderSettings(runtime.settings());
}

void LivecutAudioProcessor::process(juce::AudioBuffer<float>& buffer, bool bypass) {
    juce::ScopedNoDenormals noDenormals;
    if (isSuspended() || stream == nullptr) {
        buffer.clear();
        if (stream == nullptr)
            display.status = livecut::DisplayState::Status::preparationError;
        return;
    }
    auto& resources = *stream;
    const auto frames = buffer.getNumSamples();
    // Mono-to-stereo bus support: mirror mono input onto right output channel before processing.
    if (getTotalNumInputChannels() == 1 && buffer.getNumChannels() >= 2 && frames > 0)
        buffer.copyFrom(1, 0, buffer, 0, 0, frames);
    if (buffer.getNumChannels() >= 1) {
        inputPeakL = peakOf(buffer.getReadPointer(0), frames);
        inputPeakR = buffer.getNumChannels() >= 2 ? peakOf(buffer.getReadPointer(1), frames) : inputPeakL;
    }
    if (resources.fault || (resources.spectral && resources.spectral->fault() != livecut::spectral::Fault::none)) {
        if (frames > 0)
            observeTransport();
        failStream();
        // Graceful fallback on Spectral worker deadline: delayed dry input instead of brick-muting.
        if (resources.spectral && resources.spectral->fault() == livecut::spectral::Fault::deadline &&
            buffer.getNumChannels() >= 1) {
            passDelayedRaw(buffer.getWritePointer(0),
                           buffer.getNumChannels() >= 2 ? buffer.getWritePointer(1) : nullptr, 0, frames);
        } else {
            buffer.clear();
        }
        publishTelemetry(buffer, true);
        return;
    }
    if (frames == 0 || buffer.getNumChannels() < 1)
        return;
    modulation.pull(audioRoutes);
    curves.pull(audioCurves);
    if (!resources.recordPatch({audioRoutes, audioCurves})) {
        failStream();
        buffer.clear();
        publishTelemetry(buffer, true);
        return;
    }
    livecut::RenderContext input;
    input.inputs.params = reader.read();
    input.inputs.wheel = midiWheel;
    input.inputs.pressure = midiPressure;
    input.inputs.slide = midiSlide;
    input.inputs.cutHeld =
        midiNotes[0] != 0 || midiNotes[1] != 0 || midiPressed || editorCutHeld.load(std::memory_order_relaxed);
    midiPressed = false;
    input.bypass = bypass;
    input.resetHold = resetHoldRequested.exchange(false, std::memory_order_acq_rel);
    const auto* head = getPlayHead();
    const auto info = head != nullptr ? head->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>{};
    observeTransport(info);
    const auto sync = info ? livecut::hostSync(*info) : std::nullopt;
    if (sync) {
        input.running = true;
        input.timing = sync->timing;
        input.position = sync->position;
        input.beatsToLoopEnd = sync->beatsToLoopEnd.value_or(std::numeric_limits<double>::infinity());
        input.ppq = *info->getPpqPosition();
    } else if (wrapperType == wrapperType_Standalone && processingSampleRate > 0.0) {
        constexpr double standaloneBpm = 168.0;
        constexpr double standaloneBeatsPerBar = 4.0;
        const auto bar = static_cast<std::int64_t>(std::floor(standalonePpq / standaloneBeatsPerBar));
        input.running = true;
        input.timing = {standaloneBpm, standaloneBeatsPerBar};
        input.position = {bar, standalonePpq - static_cast<double>(bar) * standaloneBeatsPerBar};
        input.ppq = standalonePpq;
        standalonePpq += (standaloneBpm / 60.0 / processingSampleRate) * static_cast<double>(frames);
    } else if (info) {
        // Stopped: where the host is, and its tempo, for the display (nothing cuts).
        const auto ppq = info->getPpqPosition().orFallback(0.0);
        const auto bpm = info->getBpm().orFallback(input.timing.bpm);
        input.ppq = std::isfinite(ppq) ? ppq : 0.0;
        if (std::isfinite(bpm) && bpm > 0.0)
            input.timing.bpm = bpm;
    }
    if (!resources.appendContext(input, frames, transportEpochCounter)) {
        failStream();
        buffer.clear();
        publishTelemetry(buffer, true);
        return;
    }
    struct SpectralCallback {
        livecut::spectral::Stage* stage;
        SpectralCallback(livecut::spectral::Stage* s, bool offline) : stage(s) {
            if (stage)
                stage->beginCallback(offline ? livecut::spectral::Execution::offline
                                             : livecut::spectral::Execution::realtime);
        }
        ~SpectralCallback() {
            if (stage)
                stage->endCallback();
        }
    } callback(resources.spectral.get(), isNonRealtime()); // snapshot explicit host mode once
    bool produced = false;
    mixer.resetGainReductionMeter();
    float* ch0 = buffer.getWritePointer(0);
    float* ch1 = buffer.getNumChannels() >= 2 ? buffer.getWritePointer(1) : nullptr;
    for (int i = 0; i < frames; ++i) {
        auto& left = ch0[i];
        float monoRight = left;
        auto& right = ch1 != nullptr ? ch1[i] : monoRight;
        if (!std::isfinite(left))
            left = 0.0f;
        if (!std::isfinite(right))
            right = 0.0f;
        const auto physical = resources.inputFrame;
        if (!resources.cutter.ingestInputFrame(physical, {left, right}) ||
            !resources.detector.process(physical, left, right)) {
            failStream();
            buffer.clear(i, frames - i);
            break;
        }
        ++resources.inputFrame;
        const auto rendered = resources.timeline.renderFrame(physical);
        if (!rendered) {
            left = right = 0.0f;
            continue;
        }
        if (*rendered != resources.nextRender) {
            failStream();
            buffer.clear(i, frames - i);
            break;
        }
        livecut::spectral::Packet packet;
        packet.sourceFrame = *rendered;
        const juce::ScopedValueSetter<livecut::spectral::Packet*> collecting(collectingPacket,
                                                                             resources.spectral ? &packet : nullptr);
        const juce::ScopedValueSetter<bool> beforePhase(collectingAfter, false);
        const auto firstContextSample = !resources.rendering;
        if (firstContextSample) {
            if (!resources.beginRendering(*rendered) || resources.rendering->offset != 0) {
                failStream();
                buffer.clear(i, frames - i);
                break;
            }
            const auto& context = resources.rendering->context;
            const auto newEpoch = resources.renderEpoch != resources.rendering->transportEpoch;
            resources.renderEpoch = resources.rendering->transportEpoch;
            if (newEpoch)
                resources.cutter.resetRendering();
            beginRenderBlock(context, *rendered, newEpoch);
            if (!resources.spectral)
                processingRunning = context.running;
            if (context.running)
                resources.cutter.beginRenderContext(context.timing, context.position, *rendered, i, this,
                                                    std::optional<double>{context.beatsToLoopEnd});
            else if (newEpoch)
                discontinuity(i);
        }
        const auto raw = resources.cutter.rawInputFrame(*rendered);
        if (!raw) {
            failStream();
            buffer.clear(i, frames - i);
            break;
        }
        const auto& context = resources.rendering->context;
        packet.epoch = resources.rendering->transportEpoch;
        if (resources.spectral) {
            packet.raw = {raw->left, raw->right};
            packet.spectral = {renderSettings.spectralFreeze, renderSettings.spectralSmearMs,
                               spectralMix.getNextValue()};
            packet.output = {processingBeatsPerSample,
                             renderSettings.wet,
                             renderSettings.outputTrimDb,
                             context.running,
                             context.bypass,
                             renderSettings.hold,
                             firstContextSample && context.resetHold};
        }
        left = raw->left;
        right = raw->right;
        if (context.running) {
            auto& cutter = resources.cutter;
            if (renderPlay == lc::Play::held) {
                if (!cutter.isTimingSupported()) {
                    gate.resync(); // closed, but a latched Cut stays latched
                    gateGain = 0.0f;
                    cutter.setIdle(true);
                } else {
                    const auto position = cutter.renderPosition();
                    const auto touch = renderSettings.held || context.inputs.cutHeld;
                    const auto step = gate.process(
                        {false, touch, renderSettings.latch, livecut::engine::PadProgram::cut, renderSettings.quantize},
                        position.beatsIntoBar, processingBeatsPerSample);
                    cutter.setIdle(step.idle);
                    gateGain = step.gain;
                }
            }
            cutter.renderOne(*rendered, left, right, i, this);
            if (cutter.isCutting()) {
                // Where the sample just rendered ends in its phrase, before swing, while its context is open.
                renderedPosition = cutter.renderPhrasePosition();
                renderedPhrase = cutter.phraseNumber();
            }
        } else if (!resources.spectral)
            mixer.process(raw->left, raw->right, left, right);
        if (resources.spectral)
            packet.processed = {left, right};
        else {
            produced = true;
            if (context.bypass) {
                left = raw->left;
                right = raw->right;
            }
            if (context.running)
                capture.rolling().push(left, right);
        }
        processingBeat = context.running ? context.ppq + static_cast<double>(resources.rendering->offset + 1) *
                                                             processingBeatsPerSample
                                         : context.ppq;
        ++resources.nextRender;
        const auto contextEnded = ++resources.rendering->offset == resources.rendering->frameCount;
        if (contextEnded && context.running) {
            collectingAfter = true;
            resources.cutter.endRenderContext(i + 1, this);
            collectingAfter = false;
        }
        if (resources.spectral) {
            // The display rides with the delayed sample; its counters and states refresh once
            // per 64 rendered frames (and at each new context), its playhead every sample.
            if (firstContextSample || (*rendered & 63) == 0)
                chunkDisplay = sourceDisplay();
            packet.display = chunkDisplay;
            packet.display.position = renderedPosition;
            packet.display.beat = processingBeat;
            packet.display.phrase = renderedPhrase;
            packet.display.cutting = resources.cutter.isCutting();
        }
        if (contextEnded)
            resources.rendering.reset();
        if (resources.spectral) {
            const auto result = resources.spectral->process(packet); // sealed after endRenderContext
            if (result.recoveryRequired) {
                failStream();
                // Graceful delayed-dry fallback on Spectral deadline miss instead of brick-muting remaining samples.
                if (result.fault == livecut::spectral::Fault::deadline) {
                    const auto delayed = resources.cutter.rawInputFrame(physical - resources.latency);
                    left = delayed ? delayed->left : 0.0f;
                    right = delayed ? delayed->right : 0.0f;
                    passDelayedRaw(ch0, ch1, i + 1, frames);
                } else {
                    buffer.clear(i, frames - i);
                }
                break;
            }
            if (result.valid) {
                produced = true;
                renderSpectralOutput(result, left, right);
            } else
                left = right = 0.0f;
        }
        if (!resources.retireBefore(resources.nextRender)) {
            failStream();
            buffer.clear(i, frames - i);
            break;
        }
    }
    // The cutter's display state is published once a block: with the status when audio was produced.
    if (resources.fault || !produced) {
        publishTransformDisplay();
        display.status =
            resources.fault ? livecut::DisplayState::Status::streamError : livecut::DisplayState::Status::filling;
    } else
        publishDisplay();
    publishTelemetry(buffer, false);
}

void LivecutAudioProcessor::publishTelemetry(const juce::AudioBuffer<float>& output, bool now) {
    if (stream == nullptr)
        return;
    // The editor reads it once a frame: tiny host buffers publish every few, not each.
    framesSincePublish += output.getNumSamples();
    if (!now && framesSincePublish < kPublishFrames)
        return;
    framesSincePublish = 0;
    auto& resources = *stream;
    const auto& cutter = resources.cutter;
    auto& t = published;
    // The phrase before the Cutter's, whole as it completed (or as last published, if it was cut short): the
    // spectral engine still plays its end.
    if (cutter.phraseNumber() != publishedPhrase) {
        if (completedPhraseNumber == publishedPhrase)
            previousPhrase = completedPhrase;
        else
            previousPhrase = t.phrase;
        previousPhraseNumber = publishedPhrase;
        publishedPhrase = cutter.phraseNumber();
    }
    const auto spectralFault =
        resources.spectral != nullptr && resources.spectral->fault() != livecut::spectral::Fault::none;
    const auto heardDelayed = resources.spectral != nullptr && haveDelayedDisplay;
    livecut::engine::HostFacts facts;
    facts.playing = processingRunning;
    facts.engaged = renderPlay == lc::Play::always || gate.open();
    facts.released = renderPlay == lc::Play::held && !gate.engaged();
    facts.streamError = resources.fault || spectralFault;
    facts.gateGain = renderPlay == lc::Play::held ? gateGain : alwaysEntryGain;
    facts.hostPpq = heardDelayed ? delayedDisplay.beat : processingBeat;
    facts.bpm = processingBpm;
    facts.beatsPerBar = processingBeatsPerBar;
    facts.sampleRate = processingSampleRate;
    facts.latency = declaredLatency;
    facts.inPeakL = inputPeakL;
    facts.inPeakR = inputPeakR;
    // The output's peaks are what left the processor this block (after the spectral engine and the limiter).
    if (output.getNumChannels() >= 1) {
        facts.outPeakL = peakOf(output.getReadPointer(0), output.getNumSamples());
        facts.outPeakR =
            output.getNumChannels() >= 2 ? peakOf(output.getReadPointer(1), output.getNumSamples()) : facts.outPeakL;
    }
    facts.limiterGr = mixer.gainReductionDb();
    livecut::engine::fillTelemetry(t, cutter, runtime, facts);
    waves.copyTo(t);
    if (heardDelayed) {
        // The sample heard left the Cutter the spectral engine's delay ago: its phrase, its place and the transport.
        if (delayedDisplay.phrase != cutter.phraseNumber() && delayedDisplay.phrase == previousPhraseNumber)
            t.phrase = previousPhrase;
        t.cutting = delayedDisplay.cutting;
        t.position = delayedDisplay.cutting ? delayedDisplay.position : 0.0;
    } else if (cutter.isCutting())
        t.position = renderedPosition;
    telemetry.publish(t);
}

void LivecutAudioProcessor::dispatchEvent(const livecut::spectral::Event& event) {
    using Event = livecut::spectral::EventKind;
    switch (event.kind) {
    case Event::discontinuity:
        capture.rolling().interrupt();
        wetHold.interrupt();
        break;
    case Event::barStarted:
        wetHold.barStarted();
        break;
    case Event::phraseCompleted:
        capture.rolling().completePhrase();
        wetHold.completePhrase();
        break;
    case Event::phraseStarted:
        capture.rolling().startPhrase(event.fullStart);
        wetHold.startPhrase(event.fullStart, event.phraseQuarterNotes);
        break;
    }
}
void LivecutAudioProcessor::collectOrDispatch(livecut::spectral::Event event) {
    if (!collectingPacket) {
        dispatchEvent(event);
        return;
    }
    if (collectingAfter)
        collectingPacket->after.append(event);
    else
        collectingPacket->before.append(event);
}
void LivecutAudioProcessor::discontinuity(int) noexcept HBA_NONBLOCKING {
    collectOrDispatch({livecut::spectral::EventKind::discontinuity});
}
void LivecutAudioProcessor::barStarted(int, std::int64_t bar) noexcept HBA_NONBLOCKING {
    collectOrDispatch({livecut::spectral::EventKind::barStarted, false, bar});
}
void LivecutAudioProcessor::phraseCompleted(int) noexcept HBA_NONBLOCKING {
    // The phrase whole, before the Cutter starts the next (the telemetry's phrase heard, with the spectral engine).
    const auto& cutter = stream->cutter;
    cutter.reportPhrase(completedPhrase);
    completedPhraseNumber = cutter.phraseNumber();
    if (runtime.hasPhrase() && runtime.phrase().bar == completedPhrase.bar) {
        completedPhrase.startPpq = runtime.phrase().startPpq;
        completedPhrase.bpm = runtime.phrase().bpm;
        completedPhrase.freeSec = runtime.phrase().freeSec;
    }
    const auto carry = cutter.phraseCarry();
    completedPhrase.fractureOrdinal = carry.fractureOrdinal;
    completedPhrase.tapeSpinUp = carry.tapeSpinUp ? 1 : 0;
    completedPhrase.loopHeard = carry.loopHeard ? 1 : 0;
    collectOrDispatch({livecut::spectral::EventKind::phraseCompleted});
}
void LivecutAudioProcessor::phraseStarted(int, bool fullStart) noexcept HBA_NONBLOCKING {
    collectOrDispatch({livecut::spectral::EventKind::phraseStarted, fullStart, 0,
                       stream->cutter.phraseBarCount() * processingBeatsPerBar});
}
void LivecutAudioProcessor::processOutput(int, float dryLeft, float dryRight, float& left,
                                          float& right) noexcept HBA_NONBLOCKING {
    if (renderPlay == lc::Play::held) {
        left = dryLeft + gateGain * (left - dryLeft);
        right = dryRight + gateGain * (right - dryRight);
    } else if (alwaysEntryGain < 1.0f) {
        left = dryLeft + alwaysEntryGain * (left - dryLeft);
        right = dryRight + alwaysEntryGain * (right - dryRight);
        if (stream->cutter.isCutting())
            alwaysEntryGain = std::min(1.0f, alwaysEntryGain + alwaysEntryStep);
    }
    if (!collectingPacket) { // collect inner wet; consumers run at its delayed boundary
        wetHold.process(left, right, processingBeatsPerSample);
        mixer.process(dryLeft, dryRight, left, right);
    }
    waves.add(stream->cutter, dryLeft, dryRight, left, right);
}
void LivecutAudioProcessor::renderSpectralOutput(const livecut::spectral::Result& result, float& left, float& right) {
    const auto& packet = result.packet;
    const auto& context = packet.output;
    if (context.resetHold)
        wetHold.interrupt();
    wetHold.request(context.hold);
    mixer.setTargets(context.globalMix, context.trimDb, renderSettings.subAnchorHz, renderSettings.limiter);
    for (std::size_t i = 0; i < packet.before.count; ++i)
        dispatchEvent(packet.before.items[i]);
    const auto wet = result.localWet();
    left = wet.left;
    right = wet.right;
    if (context.running) {
        if (!result.holdEligible())
            wetHold.startPhrase(false, 0.0); // candidate only, retain held/latest
        wetHold.process(left, right, context.quarterNotesPerSample);
    }
    mixer.process(packet.raw.left, packet.raw.right, left, right);
    if (context.bypass) {
        left = packet.raw.left;
        right = packet.raw.right;
    }
    if (context.running)
        capture.rolling().push(left, right, result.captureHasWarmup());
    for (std::size_t i = 0; i < packet.after.count; ++i)
        dispatchEvent(packet.after.items[i]);
    delayedDisplay = packet.display;
    haveDelayedDisplay = true;
    processingRunning = context.running;
    display.spectralAvailability = result.availability;
}

void LivecutAudioProcessor::publishSpectralConfiguration() {
    display.spectralConfigured = stream->spectralEnabled;
    display.spectralFault = livecut::spectral::Fault::none;
    display.spectralAvailability =
        stream->spectralEnabled ? livecut::spectral::Availability::waiting : livecut::spectral::Availability::disabled;
    display.spectralFftSize = stream->spectral ? stream->spectral->configuration().size : 0;
    display.spectralHop = stream->spectral ? stream->spectral->configuration().hop : 0;
    display.spectralDelay = stream->spectral ? stream->spectral->latency() : 0;
    display.transformEligible = display.attackApplied = display.reverseApplied = display.transformIneligible = 0;
    display.transformReason = livecut::DisplayState::TransformReason::off;
}

livecut::spectral::DisplaySnapshot LivecutAudioProcessor::sourceDisplay() const {
    const auto& cutter = stream->cutter;
    const auto& transforms = cutter.transformStats();
    const auto& fracture = cutter.fractureDiagnostics();
    const auto& resonator = cutter.resonator().diagnostics();
    const auto& route = cutter.routeDiagnostics();
    livecut::spectral::DisplaySnapshot result;
    result.transformEligible = transforms.eligible;
    result.attackApplied = transforms.attackAligned;
    result.reverseApplied = transforms.reversed;
    result.transformIneligible = transforms.ineligible;
    result.transformReason = static_cast<int>(transforms.reason);
    result.phraseBars = cutter.phraseBarCount();
    result.unitsPerBar = cutter.activeUnitsPerBar();
    result.blockStart = cutter.blockStartUnits();
    result.blockEnd = cutter.blockEndUnits();
    result.position = cutter.positionInPhrase();
    result.beat = processingBeat;
    result.phrase = cutter.phraseNumber();
    result.cutting = cutter.isCutting();
    result.timingSupported = cutter.isTimingSupported();
    result.cutterError = static_cast<int>(cutter.error());
    result.fractureFamily = static_cast<int>(fracture.family);
    result.fractureState = static_cast<int>(fracture.state);
    result.fractureVoices = static_cast<int>(fracture.activeVoices);
    result.fractureTapeSpeed = fracture.tapeSpeed;
    result.resonatorState = static_cast<int>(resonator.state);
    result.resonatorRetuning = resonator.retuning;
    result.resonatorPending = resonator.pending;
    result.effectRoute = static_cast<int>(route.active);
    result.requestedEffectRoute = static_cast<int>(route.requested);
    result.effectRouteTransition = route.transitioning;
    return result;
}

void LivecutAudioProcessor::publishSourceDisplay(const livecut::spectral::DisplaySnapshot& source) {
    display.transformEligible = source.transformEligible;
    display.attackApplied = source.attackApplied;
    display.reverseApplied = source.reverseApplied;
    display.transformIneligible = source.transformIneligible;
    display.transformReason = static_cast<livecut::DisplayState::TransformReason>(source.transformReason);
    display.fractureFamily = static_cast<livecut::engine::FractureProcedure>(source.fractureFamily);
    display.fractureState = static_cast<livecut::engine::FractureState>(source.fractureState);
    display.fractureVoices = source.fractureVoices;
    display.fractureTapeSpeed = source.fractureTapeSpeed;
    display.resonatorState = static_cast<livecut::engine::Resonator::State>(source.resonatorState);
    display.resonatorRetuning = source.resonatorRetuning;
    display.resonatorPending = source.resonatorPending;
    display.effectRoute = static_cast<livecut::engine::EffectRoute>(source.effectRoute);
    display.requestedEffectRoute = static_cast<livecut::engine::EffectRoute>(source.requestedEffectRoute);
    display.effectRouteTransition = source.effectRouteTransition;
    display.phraseBars = source.phraseBars;
    display.unitsPerBar = source.unitsPerBar;
    display.blockStart = source.blockStart;
    display.blockEnd = source.blockEnd;
    display.position = source.position;
    display.beat = source.beat;
}

void LivecutAudioProcessor::publishTransformDisplay() {
    if (stream->spectral) {
        if (haveDelayedDisplay)
            publishSourceDisplay(delayedDisplay);
    } else
        publishSourceDisplay(sourceDisplay());
}

void LivecutAudioProcessor::applyRenderSettings(const Settings& settings) {
    renderSettings = settings;
    livecut::engine::apply(stream->cutter, settings);
    if (stream->spectral)
        spectralMix.setTargetValue(settings.spectralMix);
    else {
        mixer.setTargets(settings.wet, settings.outputTrimDb, settings.subAnchorHz, settings.limiter);
        wetHold.request(settings.hold);
    }
}

void LivecutAudioProcessor::publishDisplay() {
    using Status = livecut::DisplayState::Status;
    display.hold = wetHold.state();
    const auto source = stream->spectral ? delayedDisplay : sourceDisplay();
    publishSourceDisplay(source);
    if (!processingRunning) {
        display.status = Status::waitingForHost;
        return;
    }
    const auto error = static_cast<livecut::engine::Cutter::Error>(source.cutterError);
    if (error != livecut::engine::Cutter::Error::none) {
        display.status =
            error == livecut::engine::Cutter::Error::planOverflow ? Status::planOverflow : Status::sourceUnavailable;
        return;
    }
    if (!source.timingSupported) {
        display.status = Status::barTooLong;
        return;
    }
    if (!source.cutting) {
        display.status = Status::startingSoon;
        return;
    }
    display.status = Status::cutting;
}

juce::AudioProcessorEditor* LivecutAudioProcessor::createEditor() { return livecut::createEditor(*this); }

bool LivecutAudioProcessor::hasEditor() const { return true; }

const juce::String LivecutAudioProcessor::getName() const { return JucePlugin_Name; }
bool LivecutAudioProcessor::acceptsMidi() const { return true; }
bool LivecutAudioProcessor::producesMidi() const { return false; }
// A requested Hold can play indefinitely; JUCE maps infinity to VST3 kInfiniteTail.
double LivecutAudioProcessor::getTailLengthSeconds() const { return std::numeric_limits<double>::infinity(); }

int LivecutAudioProcessor::getNumPrograms() { return std::max(1, static_cast<int>(presets.all().size())); }
int LivecutAudioProcessor::getCurrentProgram() { return std::max(0, presets.currentIndex()); }
void LivecutAudioProcessor::setCurrentProgram(int index) {
    if (index >= 0 && index < static_cast<int>(presets.all().size())) {
        presets.load(index);
        applyRequestedMode(); // a preset that names Studio or Spectral asks for it, as from the editor
    }
}
const juce::String LivecutAudioProcessor::getProgramName(int index) {
    if (index >= 0 && index < static_cast<int>(presets.all().size()))
        return juce::String::fromUTF8(presets.all()[static_cast<std::size_t>(index)].name.c_str());
    return "Default";
}
void LivecutAudioProcessor::changeProgramName(int, const juce::String&) {}

void LivecutAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = parameters.copyState();
    state.setProperty(kStateVersion, kStateVersionValue, nullptr);
    if (const auto xml = state.createXml())
        copyXmlToBinary(*xml, destData);
}

void LivecutAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    // State that isn't ours, or isn't readable, leaves the current settings as they are.
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(parameters.state.getType()))
        return;
    auto session = juce::ValueTree::fromXml(*xml);
    if (!session.hasProperty(kStateVersion)) {
        // Saved before 3.0: its parameters were other ones, in other units. Greenfield until the first release, so
        // nothing is converted: it opens at the defaults.
        session = juce::ValueTree(parameters.state.getType());
        session.setProperty(kStateVersion, kStateVersionValue, nullptr);
    }
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names, a
    // curve) reads as a new instance has it, not as this instance last held it.
    for (const auto& spec : lc::kParamSpecs) {
        const auto id = hba::host::toJuce(spec.key);
        if (!session.getChildWithProperty("id", id).isValid()) {
            juce::ValueTree param("PARAM");
            param.setProperty("id", id, nullptr);
            param.setProperty("value", spec.def, nullptr);
            session.appendChild(param, nullptr);
        }
    }
    parameters.replaceState(session);
    // APVTS::replaceState skips setValueNotifyingHost when the snapped denormalised
    // value equals unnormalisedValue, leaving discrete/boolean parameters whose raw
    // normalised value drifted (e.g. 0.35 -> false) out of sync with the host.
    for (auto* parameter : getParameters()) {
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
            ranged != nullptr && ranged->isDiscrete()) {
            if (const auto* raw = parameters.getRawParameterValue(ranged->getParameterID())) {
                const float expected = ranged->convertTo0to1(raw->load(std::memory_order_relaxed));
                if (!juce::approximatelyEqual(ranged->getValue(), expected))
                    ranged->setValueNotifyingHost(expected);
            }
        }
    }
    curves.reloadFromState();
    modulation.reloadFromState();
    presets.reloadFromState();
    history = {}; // undo and A/B belong to the session that was replaced
    resetHoldRequested.store(true, std::memory_order_release);
    applyPending.store(true, std::memory_order_release);
}

juce::String LivecutAudioProcessor::holdStatusText() const {
    using State = livecut::engine::WetHold::State;
    switch (display.hold.load(std::memory_order_relaxed)) {
    case State::live:
        return "Live input";
    case State::waiting:
        return "Hold waiting for a fresh complete wet phrase";
    case State::pendingEntry:
        return "Hold enters on the next bar - varispeed";
    case State::held:
        return "Audio held - varispeed follows tempo (pitch changes)";
    case State::pendingRelease:
        return "Hold releases on the next bar";
    case State::oversize:
        return "Hold unavailable: wet phrase exceeds prepared capacity";
    }
    return {};
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LivecutAudioProcessor(); }

juce::String LivecutAudioProcessor::modeStatusText() const {
    const auto settings = livecut::engine::settingsFrom(reader.read());
    const auto requested = settings.requestedMode;
    const auto name = [](livecut::ProcessingMode mode) {
        return mode == livecut::ProcessingMode::live ? "Live" : "Studio";
    };
    switch (modeState()) {
    case ModeState::unprepared:
        return "Awaiting audio preparation";
    case ModeState::error:
        return "Cannot configure audio; check sample rate and available memory, then prepare again";
    case ModeState::pendingObservation:
        return "Apply pending: waiting for explicit stopped transport or audio preparation";
    case ModeState::pendingPlaying:
        return "Apply pending: stop host playback first";
    case ModeState::pendingHostChange:
        return "Apply pending: host audio configuration is changing";
    case ModeState::active:
        break;
    }
    const auto active = activeMode();
    if (requested != active || settings.requestedSpectral != activeSpectral())
        return juce::String("Pending ") + name(requested) + (settings.requestedSpectral ? " + Spectral" : "") +
               "; active " + name(active) + (activeSpectral() ? " + Spectral" : "") + ". Applies when stopped.";
    return juce::String(name(active)) + " active; " + juce::String(publishedLatency.load()) +
           " samples latency. Host compensation is host-controlled.";
}

juce::String LivecutAudioProcessor::transformStatusText() const {
    using Reason = livecut::DisplayState::TransformReason;
    juce::String reason;
    switch (display.transformReason.load(std::memory_order_relaxed)) {
    case Reason::off:
        reason = "Attack Align and Reverse are off";
        break;
    case Reason::awaitingCut:
        reason = "Waiting for the next cut";
        break;
    case Reason::searchPending:
        reason = "Attack search is still analysing; this cut keeps its planned source";
        break;
    case Reason::noAttack:
        reason = "No qualifying attack; this cut keeps its planned source";
        break;
    case Reason::sourceIncomplete:
        reason = "Complete source audio has not arrived for this cut";
        break;
    case Reason::tooLong:
        reason = "This cut needs more source audio than the available budget";
        break;
    case Reason::sourceLost:
        reason = "Selected source was lost; wet audio is gated";
        break;
    case Reason::applied:
        reason = "Selected complete source is fixed for this cut";
        break;
    case Reason::eligibleForward:
        reason = "Source eligible; reverse draw chose forward playback";
        break;
    case Reason::silentCut:
        reason = "Silent cut has no source to transform";
        break;
    case Reason::analysisError:
        reason = "Attack/source metadata unavailable for this cut";
        break;
    }
    return reason + "\nEligible " + juce::String(display.transformEligible.load()) + " | Attack aligned " +
           juce::String(display.attackApplied.load()) + " | Reversed " + juce::String(display.reverseApplied.load()) +
           " | Ineligible " + juce::String(display.transformIneligible.load());
}

juce::String LivecutAudioProcessor::spectralStatusText() const {
    using Availability = livecut::spectral::Availability;
    const auto fault = display.spectralFault.load();
    if (fault == livecut::spectral::Fault::deadline)
        return "Spectral deadline missed: passing dry audio. Stop the host to reset.";
    if (fault != livecut::spectral::Fault::none)
        return "Spectral error: output gated. Stop the host to replace the prepared stream.";
    const auto settings = livecut::engine::settingsFrom(reader.read());
    if (settings.requestedSpectral != activeSpectral())
        return "Spectral configuration pending. Applies when the host stops.";
    if (!activeSpectral())
        return "Spectral off; no additional spectral delay.";
    juce::String state;
    switch (display.spectralAvailability.load()) {
    case Availability::waiting:
        state = "Waiting for fresh analysis; spectral wet is zero";
        break;
    case Availability::priming:
        state = "Priming spectral overlap; wet coverage is partial";
        break;
    case Availability::ready:
        state = "Spectral analysis ready";
        break;
    case Availability::disabled:
        state = "Awaiting prepared spectral output";
        break;
    }
    if (settings.spectralFreeze)
        state += "; Freeze requested at the next eligible analysis";
    return state + "\nFFT " + juce::String(display.spectralFftSize.load()) + " / hop " +
           juce::String(display.spectralHop.load()) + "; additional delay " +
           juce::String(display.spectralDelay.load()) + " samples. Short loops may remain Waiting.";
}
