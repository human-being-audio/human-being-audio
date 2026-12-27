// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "wk/engine.h"

#include "wk/wet_tone.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/tilt.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>

namespace wk {

namespace {

constexpr int kJobRingCapacity = 16;
constexpr int kJobRingMask = kJobRingCapacity - 1;
constexpr int kAudioRingCapacity = 8192;
constexpr int kAudioRingMask = kAudioRingCapacity - 1;
constexpr int kStrikeLengthSamples = 38;
constexpr int kUnderrunFadeSamples = 64;
constexpr float kDcAlpha = 0.9975f;

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int gridN = 128;
    int wavefieldLatency = kWavefieldLatencySamples;
    ExecutionMode execMode = ExecutionMode::syncCpu;
    ComputeBackend reportedBackend = ComputeBackend::cpu;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    hba::core::ModPlayback<Motion> modPlayback{};

    CpuWavefieldSolver cpuSolver{};
    CpuWavefieldSolver fallbackSolver{};
    int fallbackN = 16;
    WetTone wetTone{};
    hba::dsp::Limiter limiter{};

    // Lock-free SPSC pending batch queue (audio thread produces, GPU worker consumes)
    std::array<BatchJob, kJobRingCapacity> jobRing{};
    std::atomic<std::uint64_t> jobWrite{0};
    std::atomic<std::uint64_t> jobRead{0};

    // Lock-free SPSC completed batch queue (GPU worker produces, audio thread consumes)
    std::array<BatchJob, kJobRingCapacity> doneRing{};
    std::atomic<std::uint64_t> doneWrite{0};
    std::atomic<std::uint64_t> doneRead{0};

    // Audio-thread-only input accumulation, backup ring, & output playback ringbuffers (zero allocation)
    std::array<BatchJob, kJobRingCapacity> backupRing{};
    BatchJob stagingJob{};
    int stagingPos = 0;
    std::uint64_t generation = 1;
    std::uint64_t nextStagedSeq = 0;
    std::uint64_t nextOutSeq = 0;
    std::uint64_t gpuBatchesDelivered = 0;
    bool acceleratedFallback = false;

    std::array<float, kAudioRingCapacity> outL{};
    std::array<float, kAudioRingCapacity> outR{};
    std::uint64_t outWrite = 0;
    std::uint64_t outRead = 0;
    std::uint64_t underrunSkip = 0;
    int underrunFadeRem = 0;
    float fadeFromL = 0.0f;
    float fadeFromR = 0.0f;
    float lastOutL = 0.0f;
    float lastOutR = 0.0f;

    std::array<float, kAudioRingCapacity> dryL{};
    std::array<float, kAudioRingCapacity> dryR{};
    std::uint64_t dryPos = 0;

    float dcX1L = 0.0f, dcY1L = 0.0f, dcX1R = 0.0f, dcY1R = 0.0f;

    float smExcX = 46.0f, smExcY = 58.0f;
    float smPickLX = 86.0f, smPickLY = 44.0f;
    float smPickRX = 86.0f, smPickRY = 84.0f;
    float smClamp = 0.92f;
    float smInGain = 1.0f;
    float smOutGain = 1.0f;
    float smMix = 0.5f;
    float inGain = 1.0f;
    float outGain = 1.0f;
    float envSensLin = 1.0f;
    float envAtk = 0.01f;
    float envRel = 0.001f;
    double keyAlpha = 1.0;
    bool posPrimed = false;
    bool gainPrimed = false;
    std::atomic<double> latencySeconds{static_cast<double>(kWavefieldLatencySamples) / 48000.0};

    double orbitPhase = 0.0;
    double floquetPhase = 0.0;
    double freePpq = 0.0;
    double notePpq = 0.0;
    double releaseNotePpq = -1.0;
    std::uint64_t freeSamples = 0;
    std::uint64_t noteSamples = 0;

    float envLevel = 0.0f;
    float envWarp = 0.0f;
    int controlCountdown = 0;

    // MIDI & expression state
    int activeNote = -1;
    bool noteHeld = false;
    double keyValue = 0.0;
    double keyTarget = 0.0;
    double bendValue = 0.0;
    double wheelValue = 0.0;
    double slideValue = 0.0;
    double pressureValue = 0.0;

    std::atomic<std::uint32_t> pendingUiStrikes{0};
    std::atomic<float> pendingUiStrikeAmp{1.5f};
    std::atomic<bool> pendingDamp{false};
    std::uint32_t seenUiStrikes = 0;
    int uiStrikeRem = 0;
    float uiStrikeAmp = 0.0f;
    int midiStrikeRem = 0;
    float midiStrikeAmp = 0.0f;
    bool clearNextBatch = false;

    float lastMach = 0.0f;
    float lastGpuUs = 0.0f;
    bool lastActive = false;
    Params playedParams = Params::defaults();
    ModSourceValues modSources{};
    std::array<float, kModSlotCount> routeSend{};
    TelemetrySnapshot telemetry{};

    void clearState() noexcept HBA_NONBLOCKING {
        cpuSolver.clear();
        fallbackSolver.clear();
        wetTone.reset();
        limiter.reset();
        for (auto& v : outL)
            v = 0.0f;
        for (auto& v : outR)
            v = 0.0f;
        for (auto& v : dryL)
            v = 0.0f;
        for (auto& v : dryR)
            v = 0.0f;
        dcX1L = dcY1L = dcX1R = dcY1R = 0.0f;
        lastOutL = lastOutR = 0.0f;
        fadeFromL = fadeFromR = 0.0f;
        underrunSkip = 0;
        underrunFadeRem = 0;
        stagingPos = 0;
        outRead = 0;
        outWrite = static_cast<std::uint64_t>(wavefieldLatency);
        dryPos = 0;
        jobRead.store(jobWrite.load(std::memory_order_relaxed), std::memory_order_release);
        doneRead.store(doneWrite.load(std::memory_order_relaxed), std::memory_order_release);
        ++generation;
        nextStagedSeq = 0;
        nextOutSeq = 0;
        gpuBatchesDelivered = 0;
        acceleratedFallback = false;
        clearNextBatch = true;
        uiStrikeRem = 0;
        midiStrikeRem = 0;
        envLevel = 0.0f;
        envWarp = 0.0f;
        controlCountdown = 0;
        lastMach = 0.0f;
        for (auto& v : telemetry.field)
            v = 0;
    }

    void drainDoneBatches() noexcept HBA_NONBLOCKING {
        auto r = doneRead.load(std::memory_order_relaxed);
        const auto w = doneWrite.load(std::memory_order_acquire);
        while (r < w) {
            const BatchJob& done = doneRing[static_cast<std::size_t>(r & kJobRingMask)];
            if (done.generation == generation && done.seq >= nextOutSeq && !acceleratedFallback) {
                const auto room = static_cast<std::uint64_t>(kAudioRingCapacity) -
                                  std::min<std::uint64_t>(outWrite - outRead, kAudioRingCapacity);
                if (static_cast<std::uint64_t>(done.count) > room)
                    outRead += static_cast<std::uint64_t>(done.count) - room;
                for (int i = 0; i < done.count; ++i) {
                    const auto idx = static_cast<std::size_t>(outWrite & kAudioRingMask);
                    outL[idx] = done.outL[static_cast<std::size_t>(i)];
                    outR[idx] = done.outR[static_cast<std::size_t>(i)];
                    ++outWrite;
                }
                telemetry.field = done.visField;
                lastGpuUs = done.gpuBlockUs;
                reportedBackend = done.backend;
                nextOutSeq = done.seq + 1;
                ++gpuBatchesDelivered;
            }
            ++r;
        }
        doneRead.store(r, std::memory_order_release);
    }

    void runLockFreeFallbackBatch() noexcept HBA_NONBLOCKING {
        if (nextOutSeq >= nextStagedSeq)
            return;
        BatchJob fb = backupRing[static_cast<std::size_t>(nextOutSeq & kJobRingMask)];
        if (fb.clearBefore)
            fallbackSolver.clear();
        const float scale = static_cast<float>(fallbackN) / static_cast<float>(std::max(1, gridN));
        const float maxCoord = static_cast<float>(fallbackN - 3);
        for (int i = 0; i < fb.count; ++i) {
            auto& sp = fb.params[static_cast<std::size_t>(i)];
            sp.excX = std::clamp(sp.excX * scale, 2.0f, maxCoord);
            sp.excY = std::clamp(sp.excY * scale, 2.0f, maxCoord);
            sp.excVx *= scale;
            sp.excVy *= scale;
            sp.pickLX = std::clamp(sp.pickLX * scale, 2.0f, maxCoord);
            sp.pickLY = std::clamp(sp.pickLY * scale, 2.0f, maxCoord);
            sp.pickRX = std::clamp(sp.pickRX * scale, 2.0f, maxCoord);
            sp.pickRY = std::clamp(sp.pickRY * scale, 2.0f, maxCoord);
        }
        fallbackSolver.processBatch(fb.params.data(), fb.count, fb.outL.data(), fb.outR.data());
        for (int i = 0; i < fb.count; ++i) {
            const auto idx = static_cast<std::size_t>(outWrite & kAudioRingMask);
            outL[idx] = fb.outL[static_cast<std::size_t>(i)];
            outR[idx] = fb.outR[static_cast<std::size_t>(i)];
            ++outWrite;
        }
        downsampleFieldToVis(fallbackSolver.currentField(), fallbackN, telemetry.field);
        ++nextOutSeq;
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize, int gridN) {
    impl_->sampleRate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    impl_->gridN = std::clamp(gridN, 32, 256);
    const int hostLatency = maxBlockSize > 512
                                ? ((maxBlockSize + kGpuBatchSize - 1) / kGpuBatchSize + 1) * kGpuBatchSize
                                : kWavefieldLatencySamples;
    impl_->wavefieldLatency = std::clamp(hostLatency, kWavefieldLatencySamples, 2304);
    impl_->fallbackN = std::min(impl_->gridN, 16);
    impl_->cpuSolver.prepare(impl_->gridN);
    impl_->fallbackSolver.prepare(impl_->fallbackN);
    impl_->limiter.prepare(impl_->sampleRate);
    impl_->latencySeconds.store(static_cast<double>(impl_->wavefieldLatency + impl_->limiter.latency()) /
                                    impl_->sampleRate,
                                std::memory_order_relaxed);
    impl_->posPrimed = false;
    impl_->gainPrimed = false;
    impl_->telemetry = {};
    impl_->telemetry.sampleRate = static_cast<float>(impl_->sampleRate);
    impl_->telemetry.gridN = impl_->gridN;
    impl_->clearState();
}

void Engine::reset() noexcept HBA_NONBLOCKING {
    impl_->modPlayback = {};
    impl_->orbitPhase = 0.0;
    impl_->floquetPhase = 0.0;
    impl_->freePpq = 0.0;
    impl_->notePpq = 0.0;
    impl_->releaseNotePpq = -1.0;
    impl_->freeSamples = 0;
    impl_->noteSamples = 0;
    impl_->activeNote = -1;
    impl_->noteHeld = false;
    impl_->keyValue = impl_->keyTarget = 0.0;
    impl_->bendValue = impl_->wheelValue = impl_->slideValue = impl_->pressureValue = 0.0;
    impl_->posPrimed = false;
    impl_->gainPrimed = false;
    impl_->clearState();
}

void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearState(); }

void Engine::setExecutionMode(ExecutionMode mode) noexcept HBA_NONBLOCKING { impl_->execMode = mode; }

void Engine::setBackendInfo(ComputeBackend backend) noexcept HBA_NONBLOCKING {
    impl_->reportedBackend = backend;
    impl_->telemetry.backend = backend;
}

bool Engine::fetchBatchJob(BatchJob& job) noexcept HBA_NONBLOCKING {
    const auto r = impl_->jobRead.load(std::memory_order_relaxed);
    const auto w = impl_->jobWrite.load(std::memory_order_acquire);
    if (r >= w)
        return false;
    job = impl_->jobRing[static_cast<std::size_t>(r & kJobRingMask)];
    impl_->jobRead.store(r + 1, std::memory_order_release);
    return true;
}

void Engine::publishBatchResult(const BatchJob& job) noexcept HBA_NONBLOCKING {
    const auto w = impl_->doneWrite.load(std::memory_order_relaxed);
    const auto r = impl_->doneRead.load(std::memory_order_acquire);
    if (w - r >= static_cast<std::uint64_t>(kJobRingCapacity))
        return;
    impl_->doneRing[static_cast<std::size_t>(w & kJobRingMask)] = job;
    impl_->doneWrite.store(w + 1, std::memory_order_release);
}

void Engine::triggerStrike(float amplitude) noexcept HBA_NONBLOCKING {
    impl_->pendingUiStrikeAmp.store(std::clamp(amplitude, 0.1f, 3.0f), std::memory_order_relaxed);
    impl_->pendingUiStrikes.fetch_add(1u, std::memory_order_release);
}

void Engine::triggerDamp() noexcept HBA_NONBLOCKING { impl_->pendingDamp.store(true, std::memory_order_release); }

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }

void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }

void Engine::noteOn(int midiNote, float velocity) noexcept HBA_NONBLOCKING {
    impl_->activeNote = std::clamp(midiNote, 0, 127);
    impl_->noteHeld = true;
    impl_->notePpq = 0.0;
    impl_->noteSamples = 0;
    impl_->releaseNotePpq = -1.0;
    impl_->keyTarget =
        std::clamp((static_cast<double>(impl_->activeNote) - kKeyRootMidi) / kKeySpanSemitones, -1.0, 1.0);
    impl_->midiStrikeRem = kStrikeLengthSamples;
    impl_->midiStrikeAmp = std::clamp(velocity, 0.08f, 1.0f) * 1.85f;
}

void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING {
    if (midiNote == impl_->activeNote) {
        impl_->noteHeld = false;
        impl_->releaseNotePpq = impl_->notePpq;
    }
}

void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING {
    impl_->bendValue = bendSourceValue(static_cast<double>(semitones));
}

void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->wheelValue = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}

void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->slideValue = std::clamp(static_cast<double>(norm01) * 2.0 - 1.0, -1.0, 1.0);
}

void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->pressureValue = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}

void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    if (impl_->noteHeld)
        impl_->releaseNotePpq = impl_->notePpq;
    impl_->noteHeld = false;
}

StepParams Engine::buildBaseStepParams(const Params& played, int gridN, double sampleRate, float keyRatio,
                                       float envWarp, float floquetPhase) noexcept HBA_NONBLOCKING {
    const auto mode = static_cast<SurfaceMode>(played.choice(ParamId::surfaceMode));
    const float tension = std::clamp(played[ParamId::tension], 0.0f, 1.0f);
    const float stiffness = std::clamp(played[ParamId::stiffness], 0.0f, 1.0f);
    const float crash = std::clamp(played[ParamId::crash], 0.0f, 1.0f);
    const float buckle = std::clamp(played[ParamId::buckle], 0.0f, 1.0f);
    const float decay = std::clamp(played[ParamId::decay], 0.0f, 1.0f);
    const float damping = std::clamp(played[ParamId::damping], 0.0f, 1.0f);
    const float inputWarp = std::clamp(played[ParamId::inputWarp], 0.0f, 1.0f);
    const bool frozen = played.on(ParamId::freeze);

    const float srScale = static_cast<float>(48000.0 / std::max(8000.0, sampleRate));
    float lam0 = (mode == SurfaceMode::liquidMembrane) ? (0.045f + 0.125f * tension) : (0.17f + 0.37f * tension);
    lam0 *= keyRatio * srScale;
    lam0 = std::clamp(lam0, 0.04f, 0.62f);

    const float lamMax = std::min(0.68f, lam0 + 0.28f * (0.35f + 0.65f * crash));
    const float muBase =
        (mode == SurfaceMode::bronzePlate) ? (0.015f + 0.195f * stiffness) : (0.09f * stiffness * stiffness);
    const float mu = muBase * srScale;

    StepParams p{};
    p.lambda0Sq = lam0 * lam0;
    p.lambdaHeadroom = std::max(0.0f, lamMax * lamMax - p.lambda0Sq);
    p.muSq = mu * mu;
    p.betaNonlinear = crash * crash * 540.0f;
    p.buckleGain = buckle * 0.036f;
    p.sigma0 = frozen ? 0.0f : (0.000008f + (1.0f - decay) * (1.0f - decay) * (1.0f - decay) * 0.0038f) * srScale;
    p.sigma1 = frozen ? 0.0f : (0.00008f + damping * damping * 0.0030f) * srScale;
    p.nlDamp = frozen ? 0.002f : (0.004f + 0.012f * crash);

    const float bow = std::clamp(played[ParamId::bow], 0.0f, 1.0f);
    const float wake = std::clamp(played[ParamId::machWake], 0.0f, 1.0f);
    p.bowGain = bow * 0.28f;
    p.wakeGain = wake * 0.50f;
    p.grainScale = std::clamp(played[ParamId::grain], 0.0f, 1.0f) * 0.85f;
    const float radius = 0.85f + 2.15f * std::clamp(played[ParamId::excWidth], 0.0f, 1.0f);
    p.excRadiusSq = 1.0f / (2.0f * radius * radius);

    p.clampShape = static_cast<std::uint32_t>(played.choice(ParamId::clampShape));
    p.clampPos = std::clamp(played[ParamId::clampPos], 0.0f, 1.0f);
    p.clampStiff = std::clamp(played[ParamId::clampStiff], 0.0f, 1.0f) * 38.0f;
    p.clampDamp = std::clamp(played[ParamId::clampDamp], 0.0f, 1.0f) * 0.35f;
    p.pickupVelBlend = std::clamp(played[ParamId::pickupBlend], 0.0f, 1.0f);

    p.floquetDepth = std::clamp(played[ParamId::floquetDepth], 0.0f, 1.0f) * 0.35f;
    p.floquetPhase = floquetPhase;
    const auto ordIdx = static_cast<std::size_t>(std::clamp(played.choice(ParamId::floquetOrder), 0, 3));
    p.floquetOrder = kFloquetOrders[ordIdx];
    p.tensionWarp = std::min(3.0f, envWarp * inputWarp * 5.0f);

    const bool chamberEdge = (mode == SurfaceMode::parabolicChamber);
    p.edgeAbsorb = (played.on(ParamId::edgeAbsorb) || chamberEdge) ? 1u : 0u;
    if (gridN > 0)
        enforceStability(p);
    return p;
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    if (numSamples <= 0 || left == nullptr || right == nullptr)
        return;

    hba::dsp::ScopedFlushDenormals flush;
    auto& d = *impl_;
    const double sr = d.sampleRate;
    const float nf = static_cast<float>(d.gridN);

    if (d.pendingDamp.exchange(false, std::memory_order_acq_rel))
        d.clearState();

    const std::uint32_t uiStrikes = d.pendingUiStrikes.load(std::memory_order_acquire);
    if (uiStrikes != d.seenUiStrikes) {
        d.seenUiStrikes = uiStrikes;
        d.uiStrikeRem = kStrikeLengthSamples;
        d.uiStrikeAmp = d.pendingUiStrikeAmp.load(std::memory_order_relaxed);
    }

    d.drainDoneBatches();

    const double bpm =
        std::isfinite(transport.bpm) && transport.bpm > 1.0 ? std::clamp(transport.bpm, 20.0, 400.0) : 128.0;
    const bool anchored = transport.playing && std::isfinite(transport.ppq);
    const double basePpq = anchored ? transport.ppq : d.freePpq;
    const double quartersPerSample = bpm / (60.0 * sr);
    const bool useSidechain = params.choice(ParamId::envSource) == static_cast<int>(EnvSource::sidechain) &&
                              scLeft != nullptr && scRight != nullptr;

    float inPeakL = 0.0f, inPeakR = 0.0f, outPeakL = 0.0f, outPeakR = 0.0f, peakMach = 0.0f, grDb = 0.0f;

    if (!d.posPrimed) {
        const auto initOrbit = static_cast<OrbitMode>(params.choice(ParamId::orbitMode));
        d.smExcX = std::clamp(params[ParamId::excX], 0.04f, 0.96f) * nf;
        d.smExcY = std::clamp(params[ParamId::excY], 0.04f, 0.96f) * nf;
        d.smPickLX = std::clamp(params[ParamId::pickLX], 0.04f, 0.96f) * nf;
        d.smPickLY = std::clamp(params[ParamId::pickLY], 0.04f, 0.96f) * nf;
        d.smPickRX = std::clamp(params[ParamId::pickRX], 0.04f, 0.96f) * nf;
        d.smPickRY = std::clamp(params[ParamId::pickRY], 0.04f, 0.96f) * nf;
        if (initOrbit == OrbitMode::machOrbit) {
            d.smExcX = (0.50f + 0.30f * static_cast<float>(std::cos(d.orbitPhase))) * nf;
            d.smExcY = (0.50f + 0.30f * static_cast<float>(std::sin(d.orbitPhase))) * nf;
        } else if (initOrbit == OrbitMode::figure8Whip) {
            d.smExcX = (0.50f + 0.34f * static_cast<float>(std::cos(d.orbitPhase))) * nf;
            d.smExcY = (0.50f + 0.26f * static_cast<float>(std::sin(2.0 * d.orbitPhase))) * nf;
        } else if (initOrbit == OrbitMode::pickupOrbit) {
            d.smPickLX = (0.50f + 0.26f * static_cast<float>(std::cos(d.orbitPhase))) * nf;
            d.smPickLY = (0.50f + 0.26f * static_cast<float>(std::sin(d.orbitPhase))) * nf;
            d.smPickRX = (0.50f - 0.26f * static_cast<float>(std::cos(d.orbitPhase + 1.0))) * nf;
            d.smPickRY = (0.50f - 0.26f * static_cast<float>(std::sin(d.orbitPhase + 1.0))) * nf;
        }
        d.smClamp = std::clamp(params[ParamId::clampPos], 0.04f, 0.96f);
        d.posPrimed = true;
    }

    auto split = hba::dsp::butterworth(d.playedParams[ParamId::subPivot], sr);
    auto tiltCoefs = hba::dsp::TiltCoefs::make(d.playedParams[ParamId::tilt], sr);

    for (int i = 0; i < numSamples; ++i) {
        const float rawL = std::isfinite(left[i]) ? left[i] : 0.0f;
        const float rawR = std::isfinite(right[i]) ? right[i] : 0.0f;
        inPeakL = std::max(inPeakL, std::fabs(rawL));
        inPeakR = std::max(inPeakR, std::fabs(rawR));

        const auto dWriteIdx = static_cast<std::size_t>(d.dryPos & kAudioRingMask);
        d.dryL[dWriteIdx] = rawL;
        d.dryR[dWriteIdx] = rawR;
        const auto lat = static_cast<std::uint64_t>(d.wavefieldLatency);
        const auto dReadIdx = static_cast<std::size_t>((d.dryPos - lat) & kAudioRingMask);
        const float alignedDryL = d.dryPos >= lat ? d.dryL[dReadIdx] : 0.0f;
        const float alignedDryR = d.dryPos >= lat ? d.dryR[dReadIdx] : 0.0f;
        ++d.dryPos;

        if (d.controlCountdown <= 0) {
            d.controlCountdown = kControlInterval;
            for (int k = 0; k < kMacroCount; ++k)
                d.modSources[static_cast<std::size_t>(macroSource(k))] =
                    std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
            d.modSources[static_cast<std::size_t>(ModSource::env)] = static_cast<double>(d.envLevel);
            d.modSources[static_cast<std::size_t>(ModSource::key)] = d.activeNote >= 0 ? d.keyValue : 0.0;
            d.modSources[static_cast<std::size_t>(ModSource::bend)] = d.bendValue;
            d.modSources[static_cast<std::size_t>(ModSource::wheel)] = d.wheelValue;
            d.modSources[static_cast<std::size_t>(ModSource::slide)] = d.slideValue;
            d.modSources[static_cast<std::size_t>(ModSource::pressure)] = d.pressureValue;

            const hba::dsp::LaneClock clock{
                .hostPpq = basePpq + static_cast<double>(i) * quartersPerSample,
                .notePpq = d.notePpq,
                .freeSec = static_cast<double>(d.freeSamples) / sr,
                .noteSec = static_cast<double>(d.noteSamples) / sr,
                .releasePpq = d.releaseNotePpq,
                .seed = 1u,
            };
            double motionPlayed = static_cast<double>(params[ParamId::motion]);
            const auto cfgs =
                runModulators(params, d.routes, d.curves, clock, d.modSources, motionPlayed, d.modPlayback);
            const auto sums = Matrix::sums(d.routes, d.modSources, d.routeSend);
            d.playedParams = Matrix::apply(params, sums);
            d.playedParams[ParamId::motion] = static_cast<float>(motionPlayed);

            for (int m = 0; m < kModCount; ++m) {
                const auto um = static_cast<std::size_t>(m);
                const auto time = hba::dsp::resolveLaneTime(cfgs, m);
                d.telemetry.modValue[um] =
                    static_cast<float>(d.modSources[static_cast<std::size_t>(modulatorSource(m))]);
                d.telemetry.modTime[um] = time;
                d.telemetry.modClock[um] = time.mode == ModMode::freeRun      ? clock.freeSec
                                           : time.mode == ModMode::freeRetrig ? clock.noteSec
                                           : time.mode == ModMode::sync       ? clock.hostPpq
                                                                              : clock.notePpq;
                d.telemetry.modPhase[um] = static_cast<float>(hba::dsp::resolveLanePhase(cfgs, m, clock));
            }
            const float glideMs = std::max(0.0f, d.playedParams[ParamId::glide]);
            d.keyAlpha =
                glideMs > 0.1f
                    ? hba::dsp::onePoleCoef(static_cast<double>(glideMs) * 0.001 / kFollowerTimeConstants, 1.0 / sr)
                    : 1.0;
            d.inGain = static_cast<float>(hba::dsp::dbToGain(d.playedParams[ParamId::inputGain]));
            d.outGain = static_cast<float>(hba::dsp::dbToGain(d.playedParams[ParamId::outputGain]));
            d.envSensLin = static_cast<float>(hba::dsp::dbToGain(d.playedParams[ParamId::envSens]));
            d.envAtk = static_cast<float>(
                hba::dsp::onePoleCoef(std::max(1.0e-4, static_cast<double>(d.playedParams[ParamId::envAttack]) * 0.001 /
                                                           kFollowerTimeConstants),
                                      1.0 / sr));
            d.envRel = static_cast<float>(
                hba::dsp::onePoleCoef(std::max(1.0e-3, static_cast<double>(d.playedParams[ParamId::envRelease]) *
                                                           0.001 / kFollowerTimeConstants),
                                      1.0 / sr));
            if (!d.gainPrimed) {
                d.smInGain = d.inGain;
                d.smOutGain = d.outGain;
                d.smMix = std::clamp(d.playedParams[ParamId::mix], 0.0f, 1.0f);
                d.gainPrimed = true;
            }
            split = hba::dsp::butterworth(d.playedParams[ParamId::subPivot], sr);
            tiltCoefs = hba::dsp::TiltCoefs::make(d.playedParams[ParamId::tilt], sr);
        }
        --d.controlCountdown;

        const float folSrc = useSidechain ? 0.5f * (std::fabs(scLeft[i]) + std::fabs(scRight[i]))
                                          : 0.5f * (std::fabs(rawL) + std::fabs(rawR));
        const float folTarget = std::clamp(folSrc * d.envSensLin, 0.0f, 1.0f);
        d.envLevel += (folTarget > d.envLevel ? d.envAtk : d.envRel) * (folTarget - d.envLevel);
        d.envWarp += (folSrc > d.envWarp ? 0.025f : 0.0006f) * (folSrc - d.envWarp);
        d.keyValue += d.keyAlpha * (d.keyTarget - d.keyValue);

        const Params& pl = d.playedParams;
        const float kt = std::clamp(pl[ParamId::keyTrack], 0.0f, 1.0f);
        const float semis = static_cast<float>((d.activeNote >= 0 ? d.keyValue : 0.0) * kKeySpanSemitones +
                                               d.bendValue * kKeySpanSemitones);
        const float keyRatio = kt > 1.0e-4f ? std::pow(2.0f, (semis * kt) / 12.0f) : 1.0f;

        const double flqRate = static_cast<double>(pl[ParamId::floquetRate]);
        d.floquetPhase = std::fmod(d.floquetPhase + 2.0 * std::numbers::pi * flqRate / sr, 2.0 * std::numbers::pi);

        const auto orbit = static_cast<OrbitMode>(pl.choice(ParamId::orbitMode));
        const double orbRate = std::clamp(static_cast<double>(pl[ParamId::orbitRate]), 0.1, 32.0);
        if (orbit != OrbitMode::manual)
            d.orbitPhase = std::fmod(d.orbitPhase + 2.0 * std::numbers::pi * orbRate / sr, 2.0 * std::numbers::pi);

        float tgtExcX = std::clamp(pl[ParamId::excX], 0.04f, 0.96f) * nf;
        float tgtExcY = std::clamp(pl[ParamId::excY], 0.04f, 0.96f) * nf;
        float tgtPickLX = std::clamp(pl[ParamId::pickLX], 0.04f, 0.96f) * nf;
        float tgtPickLY = std::clamp(pl[ParamId::pickLY], 0.04f, 0.96f) * nf;
        float tgtPickRX = std::clamp(pl[ParamId::pickRX], 0.04f, 0.96f) * nf;
        float tgtPickRY = std::clamp(pl[ParamId::pickRY], 0.04f, 0.96f) * nf;
        const float tgtClamp = std::clamp(pl[ParamId::clampPos], 0.04f, 0.96f);

        if (orbit == OrbitMode::machOrbit) {
            const float rad = 0.30f * nf;
            tgtExcX = 0.50f * nf + rad * static_cast<float>(std::cos(d.orbitPhase));
            tgtExcY = 0.50f * nf + rad * static_cast<float>(std::sin(d.orbitPhase));
        } else if (orbit == OrbitMode::figure8Whip) {
            tgtExcX = (0.50f + 0.34f * static_cast<float>(std::cos(d.orbitPhase))) * nf;
            tgtExcY = (0.50f + 0.26f * static_cast<float>(std::sin(2.0 * d.orbitPhase))) * nf;
        } else if (orbit == OrbitMode::pickupOrbit) {
            const float rad = 0.26f * nf;
            tgtPickLX = 0.50f * nf + rad * static_cast<float>(std::cos(d.orbitPhase));
            tgtPickLY = 0.50f * nf + rad * static_cast<float>(std::sin(d.orbitPhase));
            tgtPickRX = 0.50f * nf - rad * static_cast<float>(std::cos(d.orbitPhase + 1.0));
            tgtPickRY = 0.50f * nf - rad * static_cast<float>(std::sin(d.orbitPhase + 1.0));
        }

        const float prevExcX = d.smExcX;
        const float prevExcY = d.smExcY;
        const float alphaExc = orbit == OrbitMode::manual ? 0.045f : 0.45f;
        d.smExcX += alphaExc * (std::clamp(tgtExcX, 3.0f, nf - 4.0f) - d.smExcX);
        d.smExcY += alphaExc * (std::clamp(tgtExcY, 3.0f, nf - 4.0f) - d.smExcY);
        d.smPickLX += 0.02f * (std::clamp(tgtPickLX, 3.0f, nf - 4.0f) - d.smPickLX);
        d.smPickLY += 0.02f * (std::clamp(tgtPickLY, 3.0f, nf - 4.0f) - d.smPickLY);
        d.smPickRX += 0.02f * (std::clamp(tgtPickRX, 3.0f, nf - 4.0f) - d.smPickRX);
        d.smPickRY += 0.02f * (std::clamp(tgtPickRY, 3.0f, nf - 4.0f) - d.smPickRY);
        d.smClamp += 0.015f * (tgtClamp - d.smClamp);

        const float vxRaw = d.smExcX - prevExcX;
        const float vyRaw = d.smExcY - prevExcY;

        float strikeSample = 0.0f;
        if (d.uiStrikeRem > 0) {
            const float u =
                static_cast<float>(kStrikeLengthSamples - d.uiStrikeRem) / static_cast<float>(kStrikeLengthSamples - 1);
            const float h = 0.5f * (1.0f - std::cos(2.0f * std::numbers::pi_v<float> * u));
            strikeSample += d.uiStrikeAmp * std::max(0.65f, pl[ParamId::strikeGain]) * h * h;
            --d.uiStrikeRem;
        }
        if (d.midiStrikeRem > 0) {
            const float u = static_cast<float>(kStrikeLengthSamples - d.midiStrikeRem) /
                            static_cast<float>(kStrikeLengthSamples - 1);
            const float h = 0.5f * (1.0f - std::cos(2.0f * std::numbers::pi_v<float> * u));
            strikeSample += d.midiStrikeAmp * pl[ParamId::strikeGain] * h * h;
            --d.midiStrikeRem;
        }

        StepParams sp = buildBaseStepParams(pl, d.gridN, sr, keyRatio, d.envWarp, static_cast<float>(d.floquetPhase));
        const float c0 = std::sqrt(std::max(1.0e-4f, sp.lambda0Sq));
        const float rawSpd = std::sqrt(vxRaw * vxRaw + vyRaw * vyRaw);
        const float maxSpd = 4.0f * c0;
        const float spdScale = rawSpd > maxSpd ? (maxSpd / rawSpd) : 1.0f;
        const float vx = vxRaw * spdScale;
        const float vy = vyRaw * spdScale;

        sp.excX = d.smExcX;
        sp.excY = d.smExcY;
        sp.excVx = vx;
        sp.excVy = vy;
        sp.pickLX = d.smPickLX;
        sp.pickLY = d.smPickLY;
        sp.pickRX = d.smPickRX;
        sp.pickRY = d.smPickRY;
        sp.clampPos = d.smClamp;

        d.smInGain += 0.01f * (d.inGain - d.smInGain);
        d.smOutGain += 0.01f * (d.outGain - d.smOutGain);
        const bool mirrorStereo = pl.on(ParamId::stereoInject);
        if (mirrorStereo) {
            sp.audioIn = rawL * d.smInGain + strikeSample;
            sp.audioInR = rawR * d.smInGain;
        } else {
            sp.audioIn = 0.5f * (rawL + rawR) * d.smInGain + strikeSample;
            sp.audioInR = 0.0f;
        }

        const float mach = (rawSpd * spdScale) / c0;
        peakMach = std::max(peakMach, mach);

        d.stagingJob.params[static_cast<std::size_t>(d.stagingPos)] = sp;
        ++d.stagingPos;

        if (d.stagingPos >= kGpuBatchSize) {
            d.stagingJob.count = kGpuBatchSize;
            d.stagingJob.gridN = d.gridN;
            d.stagingJob.clearBefore = d.clearNextBatch;
            d.stagingJob.generation = d.generation;
            d.stagingJob.seq = d.nextStagedSeq++;
            d.clearNextBatch = false;
            d.stagingPos = 0;

            if (d.execMode == ExecutionMode::syncCpu) {
                if (d.stagingJob.clearBefore)
                    d.cpuSolver.clear();
                d.cpuSolver.processBatch(d.stagingJob.params.data(), kGpuBatchSize, d.stagingJob.outL.data(),
                                         d.stagingJob.outR.data());
                for (int k = 0; k < kGpuBatchSize; ++k) {
                    const auto idx = static_cast<std::size_t>(d.outWrite & kAudioRingMask);
                    d.outL[idx] = d.stagingJob.outL[static_cast<std::size_t>(k)];
                    d.outR[idx] = d.stagingJob.outR[static_cast<std::size_t>(k)];
                    ++d.outWrite;
                }
                downsampleFieldToVis(d.cpuSolver.currentField(), d.gridN, d.telemetry.field);
                d.reportedBackend = ComputeBackend::cpu;
                ++d.nextOutSeq;
            } else if (d.execMode == ExecutionMode::asyncWorker && d.acceleratedFallback) {
                d.backupRing[static_cast<std::size_t>(d.stagingJob.seq & kJobRingMask)] = d.stagingJob;
                d.runLockFreeFallbackBatch();
            } else {
                d.backupRing[static_cast<std::size_t>(d.stagingJob.seq & kJobRingMask)] = d.stagingJob;
                const auto jw = d.jobWrite.load(std::memory_order_relaxed);
                const auto jr = d.jobRead.load(std::memory_order_acquire);
                if (jw - jr < static_cast<std::uint64_t>(kJobRingCapacity)) {
                    d.jobRing[static_cast<std::size_t>(jw & kJobRingMask)] = d.stagingJob;
                    d.jobWrite.store(jw + 1, std::memory_order_release);
                }
            }
        }

        if (d.outRead >= d.outWrite) {
            d.drainDoneBatches();
            if (d.outRead >= d.outWrite && d.execMode == ExecutionMode::asyncWorker && d.gpuBatchesDelivered == 0 &&
                d.nextOutSeq < d.nextStagedSeq) {
                d.acceleratedFallback = true;
                d.runLockFreeFallbackBatch();
            }
        }

        if (d.underrunSkip > 0 && d.outRead < d.outWrite) {
            const auto skip = std::min(d.underrunSkip, d.outWrite - d.outRead);
            d.outRead += skip;
            d.underrunSkip -= skip;
        }

        float wfL = 0.0f;
        float wfR = 0.0f;
        if (d.outRead < d.outWrite) {
            const auto rIdx = static_cast<std::size_t>(d.outRead & kAudioRingMask);
            wfL = d.outL[rIdx];
            wfR = d.outR[rIdx];
            ++d.outRead;
            if (d.underrunFadeRem > 0) {
                const float t = 1.0f - static_cast<float>(d.underrunFadeRem) / static_cast<float>(kUnderrunFadeSamples);
                wfL = d.fadeFromL + t * (wfL - d.fadeFromL);
                wfR = d.fadeFromR + t * (wfR - d.fadeFromR);
                --d.underrunFadeRem;
            }
            d.lastOutL = wfL;
            d.lastOutR = wfR;
        } else {
            d.lastOutL *= 0.994f;
            d.lastOutR *= 0.994f;
            wfL = d.lastOutL;
            wfR = d.lastOutR;
            if (d.gpuBatchesDelivered > 0) {
                ++d.underrunSkip;
                d.fadeFromL = wfL;
                d.fadeFromR = wfR;
                d.underrunFadeRem = kUnderrunFadeSamples;
            }
        }

        const float dcL = wfL - d.dcX1L + kDcAlpha * d.dcY1L;
        d.dcX1L = wfL;
        d.dcY1L = dcL;
        const float dcR = wfR - d.dcX1R + kDcAlpha * d.dcY1R;
        d.dcX1R = wfR;
        d.dcY1R = dcR;

        const auto [tonedL, tonedR] =
            d.wetTone.process(static_cast<double>(dcL) * 1.10, static_cast<double>(dcR) * 1.10, split, tiltCoefs,
                              pl.on(ParamId::subMono));
        const float tgtMix = std::clamp(pl[ParamId::mix], 0.0f, 1.0f);
        d.smMix += 0.01f * (tgtMix - d.smMix);
        double l64 =
            static_cast<double>((1.0f - d.smMix) * alignedDryL + d.smMix * static_cast<float>(tonedL)) * d.smOutGain;
        double r64 =
            static_cast<double>((1.0f - d.smMix) * alignedDryR + d.smMix * static_cast<float>(tonedR)) * d.smOutGain;

        const double ceilLin = hba::dsp::dbToGain(pl[ParamId::ceiling]);
        const double limitAmt = pl.on(ParamId::limit) ? 1.0 : 0.0;
        d.limiter.process(l64, r64, ceilLin, limitAmt);
        if (limitAmt > 0.5) {
            const double g = std::max(1.0e-6, d.limiter.gain());
            grDb = std::max(grDb, static_cast<float>(-20.0 * std::log10(g)));
        }

        left[i] = std::isfinite(l64) ? static_cast<float>(l64) : 0.0f;
        right[i] = std::isfinite(r64) ? static_cast<float>(r64) : 0.0f;
        outPeakL = std::max(outPeakL, std::fabs(left[i]));
        outPeakR = std::max(outPeakR, std::fabs(right[i]));

        d.freePpq += quartersPerSample;
        d.notePpq += quartersPerSample;
        ++d.freeSamples;
        ++d.noteSamples;
    }

    d.lastMach = peakMach;
    d.lastActive = outPeakL > 1.0e-5f || outPeakR > 1.0e-5f || inPeakL > 1.0e-5f || inPeakR > 1.0e-5f ||
                   peakMach > 0.01f || d.noteHeld;

    auto& tel = d.telemetry;
    tel.sampleRate = static_cast<float>(sr);
    tel.gridN = d.gridN;
    tel.backend = d.reportedBackend;
    tel.active = d.lastActive;
    tel.frozen = d.playedParams.on(ParamId::freeze);
    tel.gpuBlockUs = d.lastGpuUs;
    tel.machNumber = peakMach;
    tel.excX = d.smExcX / nf;
    tel.excY = d.smExcY / nf;
    tel.pickLX = d.smPickLX / nf;
    tel.pickLY = d.smPickLY / nf;
    tel.pickRX = d.smPickRX / nf;
    tel.pickRY = d.smPickRY / nf;
    tel.clampPos = d.smClamp;
    tel.clampActive =
        d.playedParams[ParamId::clampStiff] > 0.01f || d.playedParams[ParamId::clampDamp] > 0.05f ? 1.0f : 0.0f;
    tel.clampShape = static_cast<std::uint8_t>(d.playedParams.choice(ParamId::clampShape));
    tel.floquetDepth = d.playedParams[ParamId::floquetDepth] * 0.35f;
    tel.floquetPhase = static_cast<float>(d.floquetPhase);
    tel.floquetOrder =
        kFloquetOrders[static_cast<std::size_t>(std::clamp(d.playedParams.choice(ParamId::floquetOrder), 0, 3))];
    tel.note = d.activeNote;
    tel.noteHeld = d.noteHeld;
    tel.envLevel = d.envLevel;
    tel.inPeakL = inPeakL;
    tel.inPeakR = inPeakR;
    tel.outPeakL = outPeakL;
    tel.outPeakR = outPeakR;
    tel.gainReductionDb = grDb;
    tel.played = d.playedParams.values;
    for (std::size_t s = 0; s < kModSourceCount; ++s)
        tel.source[s] = static_cast<float>(d.modSources[s]);
    tel.route = d.routeSend;
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    return impl_->wavefieldLatency + impl_->limiter.latency();
}
int Engine::gridN() const noexcept HBA_NONBLOCKING { return impl_->gridN; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sampleRate; }
double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    if (params.on(ParamId::freeze))
        return std::numeric_limits<double>::infinity();
    const auto [low, high] = Matrix::ends(params, routes);
    (void)low;
    const bool hasKinetic = high[ParamId::bow] > 1.0e-5f || high[ParamId::machWake] > 1.0e-5f;
    const auto orbit = static_cast<OrbitMode>(params.choice(ParamId::orbitMode));
    bool excMoves = orbit == OrbitMode::machOrbit || orbit == OrbitMode::figure8Whip;
    if (!excMoves && hasKinetic) {
        for (const auto& r : routes) {
            if (!r.active())
                continue;
            const auto dest = static_cast<std::size_t>(r.dest);
            if (dest >= kModDestCount)
                continue;
            const ParamId target = kModDests[dest].param;
            if (target != ParamId::excX && target != ParamId::excY)
                continue;
            if (r.source == ModSource::mod1 || r.source == ModSource::mod2 || r.source == ModSource::mod3 ||
                r.source == ModSource::mod4) {
                excMoves = true;
                break;
            }
        }
    }
    if (hasKinetic && excMoves)
        return std::numeric_limits<double>::infinity();
    const double maxDecay = std::clamp(static_cast<double>(high[ParamId::decay]), 0.0, 1.0);
    const double oneMinus = 1.0 - maxDecay;
    const double sigma0PerSec = (0.000008 + oneMinus * oneMinus * oneMinus * 0.0038) * 48000.0;
    return 11.0 / std::max(1.0e-4, sigma0PerSec) + impl_->latencySeconds.load(std::memory_order_relaxed) + 0.05;
}
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

} // namespace wk
