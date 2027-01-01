// SPDX-License-Identifier: GPL-3.0-or-later

#include "PluginProcessor.h"

#include "HostSync.h"

#include "lc/legacy.h"

#include <hba/host/effect_buses.h>
#include <hba/host/parameters.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <thread>

namespace {
using livecut::engine::Settings;
using P = lc::ParamId;

// Sessions this version saves carry it; one without it was saved by Livecut Redux 2.0, whose parameters were other
// ones, in other units.
const juce::Identifier kStateVersion{"livecutState"};
constexpr int kStateVersionValue = 4;
const juce::Identifier kPresetName{"presetName"};

// A session 2.0 saved, as this version plays it.
juce::ValueTree convertedSession(const juce::ValueTree& old) {
    lc::LegacyValues values;
    for (const auto& child : old) {
        if (child.hasType("PARAM"))
            values[child.getProperty("id").toString().toStdString()] =
                static_cast<float>(static_cast<double>(child.getProperty("value")));
    }
    const auto params = lc::convertLegacySession(values);
    juce::ValueTree session(old.getType());
    session.setProperty(kStateVersion, kStateVersionValue, nullptr);
    if (old.hasProperty(kPresetName))
        session.setProperty(kPresetName, old.getProperty(kPresetName), nullptr);
    for (std::size_t i = 0; i < lc::kParamCount; ++i) {
        juce::ValueTree param("PARAM");
        param.setProperty("id", hba::host::toJuce(lc::kParamSpecs[i].key), nullptr);
        param.setProperty("value", params.values[i], nullptr);
        session.appendChild(param, nullptr);
    }
    return session;
}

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
    : StudioProcessor(BusesProperties()
                          .withInput("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "Livecut", livecut::createParameterLayout(wrapperType)),
      curves(parameters, lc::defaultModCurves(), juce::Identifier("LivecutModCurves"), true), modulation(parameters),
      presets(parameters, curves, modulation), reader(parameters), spectralTestHooks(hooks) {
    parameters.state.setProperty(kStateVersion, kStateVersionValue, nullptr);
    if (const int index = presets.indexOf(livecut::Presets::defaultName); index >= 0)
        presets.load(index);
    parameters.addParameterListener(kModeId, this);
    parameters.addParameterListener(kSpectralId, this);
    startTimer(100);
}

void LivecutAudioProcessor::enterReplacementLock() {
    // Lifecycle only. Stops the latest published Spectral stage, so a callback
    // still running gates from its next frame instead of rendering on.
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

void LivecutAudioProcessor::resetPlayState(lc::Play play, double sampleRate, bool keepLatch) {
    clearSliceDisplay();
    if (keepLatch && play == lc::Play::held && renderPlay == play)
        gate.resync();
    else
        gate.prepare(sampleRate);
    alwaysEntryGain = 1.0f;
    alwaysEntryStep = 1.0f / static_cast<float>(std::max(1L, std::lround(.005 * sampleRate)));
    renderPlay = play;
    gateGain = play == lc::Play::held ? 0.0f : 1.0f;
    keys.releaseKeys();
}

void LivecutAudioProcessor::prepareToPlay(double sampleRate, int) {
    learn_.resetWheel();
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
        cpuLoad.prepare(sampleRate);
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
        auto preparedBars = livecut::RollingBarCapture::prepareStorage(sampleRate);
        livecut::RollingBarCapture::Prepared retiredBars;
        auto preparedAudition = livecut::AuditionPlayer::prepareStorage(sampleRate);
        livecut::AuditionPlayer::Prepared retiredAudition;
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
            midiLearn().depths.prepared(modulation, audioRoutes);
            audioCurves = preparedCurves;
            waves.clear();
            renderSettings = settings; // a first context never counts as a Play switch
            preparedHold.request(settings.hold);
            std::swap(wetHold, preparedHold);
            retiredCapture = capture.rolling().installPrepared(std::move(preparedCapture));
            retiredBars = capture.bars().installPrepared(std::move(preparedBars));
            retiredAudition = audition.installPrepared(std::move(preparedAudition));
            barCaptureWasRunning = false;
            mixer.prepare(sampleRate, settings.wet, settings.outputTrimDb, settings.subAnchorHz, settings.limiter);
            midiPressure = midiSlide = 0.0f;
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
        capture.bars().transportStopped();
        audition.stop();
        clearSliceDisplay();
        barCaptureWasRunning = false;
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
        capture.bars().discontinuity();
        wetHold.interrupt();
        const auto params = reader.read();
        const auto play = static_cast<lc::Play>(params.choice(P::play));
        // A stop can reach the swap before Studio renders the host's All Notes Off.
        const bool keepLatch = !retired->fault && retired->haveInput && !retired->lastRunning && !keys.pendingPanic() &&
                               retired->lastPanic < retired->nextRender;
        if (keepLatch)
            stream->pads.resumeLatch(retired->pads);
        resetPlayState(play, rate, keepLatch && !params.flag(P::padMode));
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
    return hba::host::isEffectLayoutSupported(layouts);
}

void LivecutAudioProcessor::handleMidiInput(juce::MidiMessageMetadata meta) {
    if (meta.numBytes <= 0 || meta.numBytes > 3)
        return;
    const auto msg = meta.getMessage();
    if (msg.isNoteOnOrOff()) {
        keys.note(static_cast<unsigned>(msg.getNoteNumber()), static_cast<unsigned>(msg.getChannel() - 1),
                  msg.isNoteOn() ? msg.getFloatVelocity() : 0.f);
    } else if (msg.isAllNotesOff() || msg.isAllSoundOff()) {
        keys.clear();
    } else if (msg.isResetAllControllers()) {
        midiPressure = midiSlide = 0.0f;
    } else if (msg.isController()) {
        const auto value = static_cast<float>(msg.getControllerValue());
        if (msg.getControllerNumber() == 74)
            midiSlide = std::clamp((value - 64.0f) / 63.0f, -1.0f, 1.0f);
    } else if (msg.isChannelPressure()) {
        midiPressure = static_cast<float>(msg.getChannelPressureValue()) / 127.0f;
    }
}

// The keys and wheels go to rest, what is still in the Studio's or the spectral engine's delay is not heard, and a new
// transport epoch carries no cut, roll or Hold over.
void LivecutAudioProcessor::takeReset() {
    if (!resetRequested.exchange(false, std::memory_order_acq_rel))
        return;
    keys.clear();
    learn_.resetWheel();
    midiPressure = midiSlide = 0.0f;
    if (stream != nullptr) {
        stream->haveInput = false;
        stream->silentBefore = stream->inputFrame;
    }
}

void LivecutAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    takeReset();
    learn_.process(midi);
    process(buffer, midi, false);
}

void LivecutAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto cpu = cpuLoad.measure(buffer.getNumSamples());
    takeReset();
    learn_.process(midi);
    // Keep Live's original host bypass contract. Studio always advances its
    // physical/analysis/render clocks, selecting unity delayed raw at the end.
    if (isSuspended() || stream == nullptr) {
        buffer.clear();
        return;
    }
    if (stream->mode == livecut::ProcessingMode::studio || stream->spectralEnabled) {
        process(buffer, midi, true);
    } else {
        for (auto event : midi)
            handleMidiInput(event);
        if (buffer.getNumSamples() <= 0)
            return;
        if (getTotalNumInputChannels() == 1 && buffer.getNumChannels() >= 2)
            buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());
        observeTransport();
        audition.render(nullptr, nullptr, buffer.getNumSamples(), true);
        clearSliceDisplay();
        publishBypassedMeters(buffer);
    }
}

// What passes the Live bypass is both what comes in and what goes out, and nothing limits it.
void LivecutAudioProcessor::publishBypassedMeters(const juce::AudioBuffer<float>& buffer) {
    const int frames = buffer.getNumSamples();
    if (buffer.getNumChannels() < 1 || frames <= 0)
        return;
    const float left = peakOf(buffer.getReadPointer(0), frames);
    const float right = buffer.getNumChannels() >= 2 ? peakOf(buffer.getReadPointer(1), frames) : left;
    bypassedPeakL = std::max(bypassedPeakL, left);
    bypassedPeakR = std::max(bypassedPeakR, right);
    framesSincePublish += frames;
    if (framesSincePublish < kPublishFrames)
        return;
    framesSincePublish = 0;
    published.inPeakL = published.outPeakL = bypassedPeakL;
    published.inPeakR = published.outPeakR = bypassedPeakR;
    published.limiterGr = 0.0f;
    bypassedPeakL = bypassedPeakR = 0.0f;
    telemetry.publish(published);
}

void LivecutAudioProcessor::clearSliceDisplay() {
    slicePeaks.clear();
    if (published.slice.cursor.frames > 0) {
        published.slice = {};
        telemetry.publish(published);
    }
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

void LivecutAudioProcessor::beginRenderBlock(const livecut::RenderContext& context, std::int64_t renderFrame,
                                             bool newEpoch) {
    auto& resources = *stream;
    auto& cutter = resources.cutter;
    const auto& in = context.inputs;
    if (newEpoch || !context.running)
        resources.pads.resync(renderFrame);
    resources.pads.moveBy(context.step);
    const auto play = in.params.flag(P::padMode) ? lc::Play::always : static_cast<lc::Play>(in.params.choice(P::play));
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
    resources.pads.configure(runtime.played());
    applyRenderSettings(runtime.settings());
    const auto fallbackMode = stream->pads.enabled() ? lc::choices::padCapture : renderSettings.captureMode();
    capture.bars().setFallbackMeta(context.position.bar, context.timing.bpm, context.timing.beatsPerBar, fallbackMode,
                                   static_cast<std::uint16_t>(renderSettings.seed));
}

void LivecutAudioProcessor::process(juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, bool bypass) {
    juce::ScopedNoDenormals noDenormals;
    if (isSuspended() || stream == nullptr) {
        buffer.clear();
        if (stream == nullptr)
            display.status = livecut::DisplayState::Status::preparationError;
        return;
    }
    auto& resources = *stream;
    const auto frames = buffer.getNumSamples();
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
        buffer.clear();
        publishTelemetry(buffer, true);
        return;
    }
    if (frames == 0 || buffer.getNumChannels() < 1) {
        for (const auto event : midi)
            handleMidiInput(event);
        return;
    }
    midiLearn().depths.pull(modulation, audioRoutes);
    curves.pull(audioCurves);
    if (!resources.recordPatch({audioRoutes, audioCurves})) {
        failStream();
        buffer.clear();
        publishTelemetry(buffer, true);
        return;
    }
    livecut::RenderContext input;
    auto event = midi.begin();
    while (event != midi.end() && (*event).samplePosition <= 0)
        handleMidiInput(*event++);
    input.inputs.params = reader.read();
    // Motion has always read controller values once per block. Pad expression
    // follows the original event offsets independently of that snapshot.
    const auto slideAtStart = midiSlide, pressureAtStart = midiPressure;
    for (auto it = event; it != midi.end(); ++it) {
        const auto msg = *it;
        if (msg.numBytes > 0 && msg.numBytes <= 3 && (msg.data[0] & 0xf0) != 0x90 && (msg.data[0] & 0xf0) != 0x80 &&
            !msg.getMessage().isAllNotesOff() && !msg.getMessage().isAllSoundOff())
            handleMidiInput(msg);
    }
    const auto wheel = learn_.wheel(input.inputs.params[lc::macroParam(0)], audioRoutes, lc::ModSource::wheel,
                                    hba::host::MidiLearn::WheelTiming::block);
    input.inputs.wheel = wheel.patch();
    input.inputs.pressure = midiPressure;
    input.inputs.slide = midiSlide;
    midiSlide = slideAtStart;
    midiPressure = pressureAtStart;
    input.inputs.cutHeld = editorCutHeld.load(std::memory_order_relaxed);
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
    const auto button = editorPad.load();
    bool produced = false;
    lc::SliceCursor heardSlice{};
    int sliceFrames = 0;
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
        while (event != midi.end() && (*event).samplePosition <= i)
            handleMidiInput(*event++);
        auto& delay = resources.keyDelay;
        auto liveKey = keys.take(midiPressure, midiSlide);
        if (liveKey.panic)
            resources.lastPanic = physical;
        if (!input.inputs.params.flag(P::midiNotes)) {
            liveKey.pad = -1;
            liveKey.strike = 0;
            liveKey.held = false;
        }
        if (button >= 0) {
            liveKey.pad = button & 7;
            liveKey.strike = 0x80000000u | static_cast<unsigned>(button);
            liveKey.velocity = 1.f;
        }
        if (liveKey.pad < 0 && (input.inputs.cutHeld || input.inputs.params.flag(P::held))) {
            liveKey.pad = input.inputs.params.choice(P::padDefault);
            liveKey.velocity = 1.f;
        }
        delay[static_cast<std::size_t>(physical) % delay.size()] = liveKey;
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
        const auto& key = delay[static_cast<std::size_t>(*rendered) % delay.size()];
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
            if (newEpoch) {
                resources.cutter.resetRendering();
                // Repriming the FFT on every whole-bar wrap would disqualify every bar in a one-bar loop.
                if (!context.looped || !livecut::engine::WetHold::keepsBar(context.step))
                    resources.spectralEpoch = resources.renderEpoch;
            }
            beginRenderBlock(context, *rendered, newEpoch);
            if (!resources.spectral)
                processingRunning = context.running;
            if (context.running) {
                if (newEpoch && context.looped)
                    loopShift = context.step;
                resources.cutter.beginRenderContext(context.timing, context.position, *rendered, i, this,
                                                    std::optional<double>{context.beatsToLoopEnd}, context.step);
                loopShift.reset();
            } else if (newEpoch)
                discontinuity(i);
        }
        if (key.panic) {
            resources.pads.letGo();
            gate.unlatch();
        }
        const auto raw = resources.cutter.rawInputFrame(*rendered);
        if (!raw) {
            failStream();
            buffer.clear(i, frames - i);
            break;
        }
        const auto& context = resources.rendering->context;
        if (resources.spectral) {
            packet.epoch = resources.spectralEpoch;
            packet.raw = {raw->left, raw->right};
            packet.spectral = {renderSettings.spectralFreeze, renderSettings.spectralSmearMs,
                               spectralMix.getNextValue()};
            packet.output = {processingBeatsPerSample,
                             renderSettings.wet,
                             renderSettings.outputTrimDb,
                             renderSettings.subAnchorHz,
                             context.running,
                             context.bypass,
                             renderSettings.hold,
                             firstContextSample && context.resetHold,
                             renderSettings.limiter};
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
                    const auto touch = renderSettings.held || context.inputs.cutHeld || key.held;
                    const auto step = gate.process({false, touch, renderSettings.latch, renderSettings.quantize},
                                                   position.beatsIntoBar, processingBeatsPerSample);
                    cutter.setIdle(step.idle);
                    gateGain = step.gain;
                }
            }
            if (cutter.isTimingSupported()) {
                auto pos = cutter.renderPosition();
                resources.pads.render(cutter, *raw, *rendered, pos.beatsIntoBar, processingBeatsPerSample,
                                      processingBeatsPerBar, key);
            }
            cutter.renderOne(*rendered, left, right, i, this);
            if (cutter.isCutting()) {
                // Where the sample just rendered ends in its phrase, before swing, while its context is open.
                renderedPosition = cutter.renderPhrasePosition();
                renderedPhrase = cutter.phraseNumber();
                if (!context.bypass && cutter.error() == livecut::engine::Cutter::Error::none)
                    packet.slice = cutter.sliceCursor();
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
            if (context.running) {
                capture.rolling().push(left, right);
                capture.bars().push(left, right, false, processingBeatsPerSample);
                barCaptureWasRunning = true;
            } else if (barCaptureWasRunning) {
                capture.bars().transportStopped();
                barCaptureWasRunning = false;
            }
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
            packet.display.unitsPerBar = resources.cutter.activeUnitsPerBar();
            packet.display.position = renderedPosition;
            packet.display.beat = processingBeat;
            packet.display.phrase = renderedPhrase;
            packet.display.cutting = resources.cutter.isCutting();
        }
        if (contextEnded)
            resources.rendering.reset();
        auto heardFrame = *rendered;
        if (resources.spectral) {
            const auto result = resources.spectral->process(packet); // sealed after endRenderContext
            if (result.recoveryRequired) {
                failStream();
                buffer.clear(i, frames - i);
                break;
            }
            if (result.valid) {
                produced = true;
                renderSpectralOutput(result, left, right);
                heardSlice = result.packet.slice;
                heardFrame = result.packet.sourceFrame;
            } else {
                left = right = 0.0f;
                heardSlice = {};
            }
        } else
            heardSlice = packet.slice;
        if (heardFrame < resources.silentBefore) {
            left = right = 0.0f;
            heardSlice = {};
        }
        sliceFrames = heardSlice.frames > 0 && !wetHold.isHeld() ? sliceFrames + 1 : 0;
        if (ch1 == nullptr)
            left = 0.5f * (left + right);
        if (!resources.retireBefore(resources.nextRender)) {
            failStream();
            buffer.clear(i, frames - i);
            break;
        }
    }
    if (bypass)
        audition.render(nullptr, nullptr, frames, true);
    else if (!resources.fault) {
        const bool auditionBlocked = input.running && wrapperType != wrapperType_Standalone;
        audition.render(ch0, ch1, frames, auditionBlocked);
    }
    // Measure the final host buffer. A hold, bypass or transport stop in a
    // delayed context can split it, even if the host is now running again.
    const bool sliceEnded = sliceFrames == 0 && published.slice.cursor.frames > 0;
    if (sliceFrames > 0 && !resources.fault) {
        const auto start = frames - sliceFrames;
        slicePeaks.add(heardSlice, ch0 + start, ch1 ? ch1 + start : nullptr, sliceFrames);
    } else
        slicePeaks.clear();
    // The cutter's display state is published once a block: with the status when audio was produced.
    if (resources.fault || !produced) {
        publishTransformDisplay();
        display.status =
            resources.fault ? livecut::DisplayState::Status::streamError : livecut::DisplayState::Status::filling;
    } else
        publishDisplay();
    publishTelemetry(buffer, sliceEnded || resources.fault);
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
    const auto& pads = resources.pads;
    t.activePad = pads.active;
    t.pendingPad = pads.queued;
    t.padStep = pads.cursor;
    t.syncError = pads.offset;
    t.calibrated = pads.confidence >= 4;
    t.hasTake = pads.hasTake;
    t.lastTake = pads.previous;
    waves.copyTo(t);
    if (facts.streamError || !facts.playing)
        slicePeaks.clear();
    slicePeaks.copyTo(t.slice);
    if (heardDelayed) {
        // The sample heard left the Cutter the spectral engine's delay ago: its phrase, its place and the transport.
        if (delayedDisplay.phrase != cutter.phraseNumber() && delayedDisplay.phrase == previousPhraseNumber)
            t.phrase = previousPhrase;
        t.cutting = delayedDisplay.cutting;
        // In the report's units: a Grid change the Cutter has counted the phrase again by may not be heard yet.
        t.position = delayedDisplay.cutting
                         ? delayedDisplay.position * t.phrase.unitsPerBar / std::max(delayedDisplay.unitsPerBar, 1)
                         : 0.0;
    } else if (cutter.isCutting())
        t.position = renderedPosition;
    telemetry.publish(t);
}

void LivecutAudioProcessor::dispatchEvent(const livecut::spectral::Event& event) {
    using Event = livecut::spectral::EventKind;
    switch (event.kind) {
    case Event::discontinuity:
        capture.rolling().interrupt();
        capture.bars().discontinuity();
        wetHold.interrupt();
        break;
    case Event::loopedBack:
        capture.rolling().interrupt();
        capture.bars().discontinuity();
        wetHold.loopedBack(event.shiftBeats);
        break;
    case Event::barStarted:
        capture.bars().beginBar(event.bar, event.bpm, event.beatsPerBar, event.procedure, event.seed);
        wetHold.barStarted(event.beatsPerBar);
        break;
    case Event::phraseCompleted:
        capture.rolling().completePhrase();
        wetHold.completePhrase();
        break;
    case Event::phraseStarted:
        capture.rolling().startPhrase(event.fullStart, false);
        capture.bars().updateLiveMeta(event.procedure, event.seed);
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
    livecut::spectral::Event event{livecut::spectral::EventKind::discontinuity};
    if (loopShift) {
        event.kind = livecut::spectral::EventKind::loopedBack;
        event.shiftBeats = *loopShift;
    }
    collectOrDispatch(event);
}
void LivecutAudioProcessor::barStarted(int, std::int64_t bar) noexcept HBA_NONBLOCKING {
    const auto mode = stream->pads.enabled() ? lc::choices::padCapture : renderSettings.captureMode();
    livecut::spectral::Event ev;
    ev.kind = livecut::spectral::EventKind::barStarted;
    ev.bar = bar;
    ev.bpm = processingBpm;
    ev.beatsPerBar = processingBeatsPerBar;
    ev.procedure = mode;
    ev.seed = static_cast<std::uint16_t>(renderSettings.seed);
    collectOrDispatch(ev);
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
    const auto& cutter = stream->cutter;
    livecut::spectral::Event ev;
    ev.kind = livecut::spectral::EventKind::phraseStarted;
    ev.fullStart = fullStart;
    ev.phraseQuarterNotes = cutter.phraseBarCount() * processingBeatsPerBar;
    ev.procedure = stream->pads.enabled() ? lc::choices::padCapture : cutter.phraseProcedure();
    ev.seed = static_cast<std::uint16_t>(cutter.activeSeed());
    collectOrDispatch(ev);
}
void LivecutAudioProcessor::beforeEffects(float& left, float& right) noexcept HBA_NONBLOCKING {
    const auto& pads = stream->pads;
    if (pads.enabled()) {
        left = pads.wet.left;
        right = pads.wet.right;
    }
}
void LivecutAudioProcessor::processOutput(int, float dryLeft, float dryRight, float& left,
                                          float& right) noexcept HBA_NONBLOCKING {
    if (stream->pads.enabled()) {
        const float mix = stream->pads.mix;
        left = dryLeft + mix * (left - dryLeft);
        right = dryRight + mix * (right - dryRight);
    } else if (renderPlay == lc::Play::held) {
        left = dryLeft + gateGain * (left - dryLeft);
        right = dryRight + gateGain * (right - dryRight);
    } else if (alwaysEntryGain < 1.0f) {
        left = dryLeft + alwaysEntryGain * (left - dryLeft);
        right = dryRight + alwaysEntryGain * (right - dryRight);
        if (stream->cutter.isCutting())
            alwaysEntryGain = std::min(1.0f, alwaysEntryGain + alwaysEntryStep);
    }
    stream->pads.joinOutput(left, right);
    if (!collectingPacket) { // collect inner wet; consumers run at its delayed boundary
        wetHold.process(left, right, processingBeatsPerSample);
        mixer.process(dryLeft, dryRight, left, right);
    }
    waves.add(stream->cutter, dryLeft, dryRight);
}
void LivecutAudioProcessor::renderSpectralOutput(const livecut::spectral::Result& result, float& left, float& right) {
    const auto& packet = result.packet;
    const auto& context = packet.output;
    if (context.resetHold)
        wetHold.interrupt();
    wetHold.request(context.hold);
    mixer.setTargets(context.globalMix, context.trimDb, context.subAnchorHz, context.limiter);
    for (std::size_t i = 0; i < packet.before.count; ++i)
        dispatchEvent(packet.before.items[i]);
    const auto wet = result.localWet();
    left = wet.left;
    right = wet.right;
    if (context.running) {
        if (!result.holdEligible())
            wetHold.dropRecording(); // retain held/latest
        wetHold.process(left, right, context.quarterNotesPerSample);
    }
    mixer.process(packet.raw.left, packet.raw.right, left, right);
    if (context.bypass) {
        left = packet.raw.left;
        right = packet.raw.right;
    }
    if (context.running) {
        capture.rolling().push(left, right, result.captureHasWarmup());
        capture.bars().push(left, right, result.captureHasWarmup(), context.quarterNotesPerSample);
        barCaptureWasRunning = true;
    } else if (barCaptureWasRunning) {
        capture.bars().transportStopped();
        barCaptureWasRunning = false;
    }
    for (std::size_t i = 0; i < packet.after.count; ++i)
        dispatchEvent(packet.after.items[i]);
    delayedDisplay = packet.display;
    haveDelayedDisplay = true;
    processingRunning = context.running;
}

void LivecutAudioProcessor::publishSpectralConfiguration() {
    display.spectralConfigured = stream->spectralEnabled;
    display.spectralFault = livecut::spectral::Fault::none;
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
    result.effectRoute = static_cast<int>(route.active);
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
    display.effectRoute = static_cast<livecut::engine::EffectRoute>(source.effectRoute);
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

double LivecutAudioProcessor::getTailLengthSeconds() const {
    // Each control at whichever end of its routes rings longest, as a lane or macro may move it after the host asks.
    const auto [low, high] = lc::Matrix::ends(currentParams(), playedRoutes());
    const auto most = [&](P id) { return std::max(low.real(id), high.real(id)); };
    const auto on = [&](P id) { return low.flag(id) || high.flag(id); };
    // Hold loops a phrase and Freeze holds the spectrum until switched off; JUCE reports infinity as VST3's
    // kInfiniteTail and CLAP's INT32_MAX.
    if (on(P::hold) || (on(P::spectral) && on(P::freeze)))
        return std::numeric_limits<double>::infinity();

    // A cut replays input up to a bar old; slower bars pass through untouched.
    const double bpm = display.bpm.load(std::memory_order_relaxed);
    const double beatsPerBar = display.beatsPerBar.load(std::memory_order_relaxed);
    const double bar = bpm > 0.0 && beatsPerBar > 0.0
                           ? std::min(beatsPerBar * 60.0 / bpm, livecut::engine::Cutter::maxBarSeconds)
                           : livecut::engine::Cutter::maxBarSeconds;
    // The resonator's and the Sweep's decays are times to -60 dB; half as long again reaches -90 dB.
    double ring = 0.0;
    if (on(P::resonatorOn))
        ring = std::max(ring, 1.5e-3 * static_cast<double>(most(P::resonatorDecay)));
    if (most(P::tailLevel) > 0.0f)
        ring = std::max(ring, 1.5e-3 * static_cast<double>(most(P::tailDecay)));
    // Smear is a time constant: each one lets the spectrum fall by e, so -90 dB takes 4.5 ln 10 of them.
    if (on(P::spectral))
        ring = std::max(ring, 4.5 * std::numbers::ln10 * 1.0e-3 * static_cast<double>(most(P::smear)));
    const double rate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    return static_cast<double>(getLatencySamples()) / rate + bar + ring;
}

hba::host::HostPrograms::Bank LivecutAudioProcessor::programBank() {
    auto bank = hba::host::HostPrograms::bankOf(presets);
    bank.load = [this](int index) {
        presets.load(index);
        applyRequestedMode(); // a preset that names Studio or Spectral asks for it, as from the editor
    };
    return bank;
}

void LivecutAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = parameters.copyState();
    state.setProperty(kStateVersion, kStateVersionValue, nullptr);
    writeSession(std::move(state), destData);
}

bool LivecutAudioProcessor::restoreSession(const void* data, int sizeInBytes) {
    // State that isn't ours, or isn't readable, leaves the current settings as they are.
    const auto xml = sessionXml(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(parameters.state.getType()))
        return false;
    auto session = juce::ValueTree::fromXml(*xml);
    if (!session.hasProperty(kStateVersion))
        session = convertedSession(session);
    else if (static_cast<int>(session.getProperty(kStateVersion, 0)) < kStateVersionValue) {
        if (!session.getChildWithProperty("id", "midiNotes").isValid()) {
            juce::ValueTree param("PARAM");
            param.setProperty("id", "midiNotes", nullptr);
            param.setProperty("value", 1.0f, nullptr);
            session.appendChild(param, nullptr);
        }
        session.setProperty(kStateVersion, kStateVersionValue, nullptr);
    }
    // Migrate legacy v3 session keys ("fade" -> "declick", "reader" Grain/Tape -> "procedure") and strip them
    // so subsequent project saves never re-trigger migration over newer user edits.
    if (const auto oldFade = session.getChildWithProperty("id", "fade"); oldFade.isValid()) {
        if (!session.getChildWithProperty("id", "declick").isValid()) {
            juce::ValueTree param("PARAM");
            param.setProperty("id", "declick", nullptr);
            param.setProperty(
                "value", lc::clampValue(lc::spec(lc::ParamId::declick), static_cast<float>(oldFade["value"])), nullptr);
            session.appendChild(param, nullptr);
        }
        session.removeChild(oldFade, nullptr);
    }
    if (const auto oldReader = session.getChildWithProperty("id", "reader"); oldReader.isValid()) {
        const int r = static_cast<int>(std::lround(static_cast<double>(oldReader["value"])));
        if (r == 1 || r == 2) {
            const float mapped = static_cast<float>(r == 1 ? lc::Procedure::flip : lc::Procedure::tape);
            if (r == 2 && !session.getChildWithProperty("id", "tapeLayout").isValid()) {
                juce::ValueTree layout("PARAM");
                layout.setProperty("id", "tapeLayout", nullptr);
                layout.setProperty("value", static_cast<float>(lc::TapeLayout::cycle), nullptr);
                session.appendChild(layout, nullptr);
            }
            if (auto procNode = session.getChildWithProperty("id", "procedure"); procNode.isValid())
                procNode.setProperty("value", mapped, nullptr);
            else {
                juce::ValueTree param("PARAM");
                param.setProperty("id", "procedure", nullptr);
                param.setProperty("value", mapped, nullptr);
                session.appendChild(param, nullptr);
            }
        }
        session.removeChild(oldReader, nullptr);
    }
    // A session starts from the defaults: whatever it does not carry (a parameter, the routes, the macros' names, a
    // curve) reads as a new instance has it, not as this instance last held it.
    parameters.replaceState(session);
    learn_.restore(session);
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
    resetHoldRequested.store(true, std::memory_order_release);
    applyPending.store(true, std::memory_order_release);
    return true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new LivecutAudioProcessor(); }
