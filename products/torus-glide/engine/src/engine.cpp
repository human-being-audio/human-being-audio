// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tg/engine.h"

#include "tg/pad.h"

#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/pitch.h>

#include <algorithm>
#include <cmath>

namespace tg {

namespace {
constexpr double kFdnModulationMs = 0.42;
// Space at or under this leaves the chorus and the halo out of the mix.
constexpr double kSpaceOff = 0.005;
} // namespace

void FilterChannel::reset(std::uint32_t seed) noexcept HBA_NONBLOCKING {
    first_.reset();
    second_.reset();
    ladder_.reset(seed);
    stagger_.reset();
    shifter_.reset();
    vari_.reset();
}

double FilterChannel::process(const manifold::FilterCoefs& c, double x, double shiftSign,
                              const hba::dsp::HilbertCoefs& hilbert) noexcept HBA_NONBLOCKING {
    switch (c.mode) {
    case FilterMode::lp12:
        return first_.lowpass(c.c1, x);
    case FilterMode::lp24:
        return second_.lowpass(c.c1, hba::dsp::softS1Limit(first_.lowpass(c.c1, x), 1.45));
    case FilterMode::bandpass:
        return first_.bandpass(c.c1, x) * manifold::kBandpassGain;
    case FilterMode::neuroNotch: {
        const double band = first_.bandpass(c.c1, x);
        const double lift = second_.bandpass(c.c2, x);
        return x - manifold::kNotchCut * band + manifold::kNotchLift * lift;
    }
    case FilterMode::postPole1:
        return ladder_.process(x, c.g, c.res, 4, true, c.ladderDrive);
    case FilterMode::stagger5:
        return stagger_.process(x, c.stagger);
    case FilterMode::freqShift:
        return shifter_.process(x, shiftSign * c.shiftHz, c.feedback, hilbert, 1.0);
    case FilterMode::variSlope:
        return vari_.process(x, c.vari, c.slope, 0);
    }
    return x;
}

void Engine::prepare(double sampleRate, int /*maxBlockSize*/, int oversamplingFactor) {
    sampleRate_ = sampleRate > 8000.0 ? sampleRate : 48000.0;
    oversamplingFactor_ =
        (oversamplingFactor == 2 || oversamplingFactor == 4 || oversamplingFactor == 8) ? oversamplingFactor : 4;

    oversamplerL_.prepare(oversamplingFactor_);
    oversamplerR_.prepare(oversamplingFactor_);
    hilbertCoefs_ = hba::dsp::HilbertCoefs::make(sampleRate_);
    dcL_.prepare(16.0, sampleRate_);
    dcR_.prepare(16.0, sampleRate_);
    limiter_.prepare(sampleRate_);

    // Mutually prime FDN diffusion lengths scaled with the sample rate (allocated here, never in process).
    constexpr auto& kFdnMs = manifold::kHaloLineMs;
    static_assert(kFdnMs.size() == kFdnLines);
    const int modulationHeadroom =
        std::max(24, static_cast<int>(std::ceil(kFdnModulationMs * 0.001 * sampleRate_)) + 2);
    for (int j = 0; j < kFdnLines; ++j) {
        const auto ji = static_cast<std::size_t>(j);
        // Nominal tap (the line length plus its extra samples), with room for its full modulation excursion at this
        // rate.
        const int delay =
            static_cast<int>(std::lround(kFdnMs[ji] * 0.001 * sampleRate_)) + manifold::kHaloLineExtraSamples;
        fdnDelaySamples_[ji] = delay;
        fdnBuf_[ji].assign(static_cast<std::size_t>(delay + modulationHeadroom), 0.0);
    }

    reset();
}

void Engine::reset() noexcept HBA_NONBLOCKING {
    for (auto& x : keysDown_)
        x = false;
    heldNotes_.clear();
    fingers_ = {};
    pitchBendSt_ = 0;
    modWheel_ = aftertouch_ = 0;
    timbreCc_ = 0.5f;
    sustainDown_ = false;
    gateOpen_ = false;
    keySwitchScene_ = -1;
    envLevel_ = 0.0;
    envUnit_ = 0.0;
    noteCounter_ = 0;
    noteRandom_ = 0.0;
    noteSamples_ = 0;
    notePpq_ = 0.0;
    freeSamples_ = 0;
    modPlayback_ = {};
    releasePpq_ = -1.0;
    gateWasOpen_ = false;
    for (auto& x : prevModSends_)
        x = 0.0;
    freePpq_ = 0.0;
    retrigPpq_.reset();
    lastTransportPpq_ = 0.0;
    run_ = {};
    prevLoopCycles_ = 0.0;
    hasPrevLoopCycles_ = false;
    padSpiralOffset_ = 0.0;
    padMobiusOffset_ = 0.0;
    mobiusCycleOffset_ = 0;

    rootMidiSmooth_.reset();
    morphSmooth_.reset();
    filterSmooth_.reset();
    driveSmooth_.reset();
    spaceSmooth_.reset();
    subAnchorSmooth_.reset();
    subWarmthSmooth_.reset();
    bellCenterSmooth_.reset();
    outputGainSmooth_.reset();
    padActiveSmooth_.reset();
    padXSmooth_.reset();
    padYSmooth_.reset();
    spiralVelSmooth_.reset();
    targetSpiralVel_ = 1.0;
    detuneSmooth_.reset();
    widthSmooth_.reset();
    for (auto& s : voicePitchSmooth_)
        s.reset();
    for (auto& r : voicePitchRamp_)
        r.snap(41.0);
    voiceRampPrimed_ = false;
    controlPrimed_ = false;
    attackMsCached_ = releaseMsCached_ = glideMsCached_ = subCutoffCached_ = -1.0;

    for (int v = 0; v < kVoiceCount; ++v) {
        for (int k = 0; k < kOctaveCount; ++k) {
            // Deterministic golden-ratio phase spread prevents constructive peak pileup at note start.
            const double seed = hba::dsp::frac(0.6180339887 * static_cast<double>(v * kOctaveCount + k));
            partials_[static_cast<std::size_t>(v)][static_cast<std::size_t>(k)] = {seed, hba::dsp::frac(seed + 0.37),
                                                                                   seed};
        }
    }

    bodyHpL_.reset();
    bodyHpR_.reset();
    subLp_.reset();
    subWarmthLp_.reset();
    oversamplerL_.reset();
    oversamplerR_.reset();
    shaperL_.reset();
    shaperR_.reset();
    filterL_.reset(0x5A170001u);
    filterR_.reset(0x5A170002u);
    for (auto& x : spaceBufL_)
        x = 0.0;
    for (auto& x : spaceBufR_)
        x = 0.0;
    spaceWritePos_ = 0;
    spaceLfo1_ = 0.0;
    spaceLfo2_ = 0.33;
    spaceLfo3_ = 0.67;

    clearHalo();
    for (int j = 0; j < kFdnLines; ++j) {
        const auto ji = static_cast<std::size_t>(j);
        fdnPos_[ji] = 0;
        fdnLfo_[ji] = static_cast<double>(j) * 0.25;
    }

    dcL_.reset();
    dcR_.reset();
    limiter_.reset();
    silentTailSamples_ = tailDrainSamples_ = 0;

    mpeConfigured_ = false;
    mpeThrottleCounter_ = 0;
    // A note sent is still owed its note-off, which the next block that sends any sends.
    for (auto& mv : mpeVoices_)
        mv = {.active = mv.active, .pitch = {.note = mv.pitch.note}};
    mpeOffsOwed_ = true;
    telemetry_ = {};
}

// What the lines hold would play when Space brings the halo back, however much later.
void Engine::clearHalo() noexcept HBA_NONBLOCKING {
    if (!haloHolds_)
        return;
    for (auto& line : fdnBuf_)
        for (double& sample : line)
            sample = 0.0;
    fdnLp_ = {};
    fdnHp_ = {};
    haloHolds_ = false;
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    return limiter_.latency() + oversamplerL_.latencySamples();
}

// The times and the crossover a block starts with before its first control tick has read the routes: the set values.
void Engine::primeControl(const Params& params) noexcept HBA_NONBLOCKING {
    const double invSr = 1.0 / sampleRate_;
    attackMsCached_ = static_cast<double>(params[ParamId::attackMs]);
    releaseMsCached_ = static_cast<double>(params[ParamId::releaseMs]);
    glideMsCached_ = static_cast<double>(params[ParamId::glideMs]);
    attackCoef_ = hba::dsp::onePoleCoef(manifold::attackTau(attackMsCached_), invSr);
    releaseCoef_ = hba::dsp::onePoleCoef(manifold::releaseTau(releaseMsCached_), invSr);
    glideCoef_ = hba::dsp::onePoleCoef(manifold::glideTau(glideMsCached_), invSr);
    subCutoffCached_ = static_cast<double>(params[ParamId::subCutoff]);
    subSplitCoefs_ = hba::dsp::butterworth(subCutoffCached_, sampleRate_);
    subWarmthCoefs_ = hba::dsp::butterworth(manifold::subWarmthCutoffHz(subCutoffCached_), sampleRate_);
    targetSubAnchor_ = static_cast<double>(params[ParamId::subAnchor]);
    targetSubWarmth_ = static_cast<double>(params[ParamId::subWarmth]);
    targetDetuneCt_ = static_cast<double>(params[ParamId::detune]);
    targetWidth_ = static_cast<double>(params[ParamId::width]);
    targetOutGain_ = hba::dsp::dbToGain(static_cast<double>(params[ParamId::outputDb]));
    pulseWidth_ = static_cast<double>(params[ParamId::pulseWidth]);
    controlPrimed_ = true;
}

void Engine::flushBypass(OutMidiBuffer* mpeOut) noexcept HBA_NONBLOCKING {
    if (mpeOut != nullptr) {
        mpeOut->clear();
        emitMpeAllNotesOff(*mpeOut, 0);
    }
    telemetry_.peakL = 0.0f;
    telemetry_.peakR = 0.0f;
    telemetry_.rmsLevel = 0.0f;
    telemetry_.limiterGain = 1.0f;
    telemetry_.gainReductionDb = 0.0f;
    telemetry_.sounding = false;
}

void Engine::process(const Params& params, const Transport& transport, float* outL, float* outR, int numSamples,
                     OutMidiBuffer* mpeOut) noexcept HBA_NONBLOCKING {
    hba::dsp::ScopedFlushDenormals flushDenormals;

    if (mpeOut != nullptr)
        mpeOut->clear();
    if (numSamples <= 0 || outL == nullptr || outR == nullptr)
        return;

    const bool bypassed = params.flag(ParamId::bypass);
    render(params, transport, outL, outR, numSamples, bypassed ? nullptr : mpeOut);
    if (bypassed) {
        for (int i = 0; i < numSamples; ++i)
            outL[i] = outR[i] = 0.0f;
        flushBypass(mpeOut);
    }
}

void Engine::render(const Params& params, const Transport& transport, float* outL, float* outR, int numSamples,
                    OutMidiBuffer* mpeOut) noexcept HBA_NONBLOCKING {
    if (mpeOffsOwed_ && mpeOut != nullptr) {
        emitMpeAllNotesOff(*mpeOut, 0);
        mpeOffsOwed_ = false;
    }
    if (!controlPrimed_)
        primeControl(params);

    const double sr = sampleRate_;
    const double invSr = 1.0 / sr;
    const double bpm = std::clamp(transport.bpm, kMinBpm, kMaxBpm);
    const double beatsPerSample = (bpm / 60.0) * invSr;

    if (transport.playing)
        freePpq_ = transport.ppq;
    // A jump moves the note's start along with the host, so Note Retrig's loop goes on from where it was.
    const double ahead = freePpq_ - (lastTransportPpq_ + beatsPerSample);
    if (const bool moved = run_.moved(ahead, bpm, transport.blockSeconds); moved && retrigPpq_ && hasPrevLoopCycles_)
        *retrigPpq_ += ahead;

    // The block's choices (not destinations: they hold for the block).
    const auto mode = manifold::modeOf(params);
    const int rootPc = params.choice(ParamId::rootKey);
    const double loopBeats = manifold::loopBeats(params);
    const double ratioSemi = manifold::ratioSemitones(params);
    const SpiralChord spiralChord = spiralChordForStack(params.choice(ParamId::spiralStack));
    std::array<double, kVoiceCount> spiralChordRatio{};
    for (std::size_t v = 0; v < spiralChordRatio.size(); ++v)
        spiralChordRatio[v] = std::exp2(spiralChord.intervals[v] / 12.0);
    const double phaseOffset = std::clamp(static_cast<double>(params[ParamId::phaseOffset]), 0.0, 1.0);
    const auto spiralDir = static_cast<SpiralDir>(params.choice(ParamId::spiralDir));
    const auto timbre = static_cast<TimbreKind>(params.choice(ParamId::timbre));
    const int driveModel = params.choice(ParamId::driveModel);
    const int filterModeChoice = params.choice(ParamId::filterMode);
    const bool useKeySwitch = params.flag(ParamId::keySwitch);
    const bool retrig = params.flag(ParamId::retrig);
    const bool useLimiter = params.flag(ParamId::limiter);
    const bool mpeEnabled = params.flag(ParamId::mpeOut);
    const int mpeRangeSt = static_cast<int>(kMpeRanges[static_cast<std::size_t>(params.choice(ParamId::mpeRange))]);

    const auto padProg = static_cast<PadProgram>(params.choice(ParamId::padProgram));
    const double targetPadX = std::clamp(static_cast<double>(params[ParamId::padX]), 0.0, 1.0);
    const double targetPadY = std::clamp(static_cast<double>(params[ParamId::padY]), 0.0, 1.0);
    const bool padEngaged = params.flag(ParamId::padTouch) || params.flag(ParamId::padHold);
    // A touch moves the notes being played; it sounds a drone of its own only when the player turns Touch Play on.
    const bool padDrone =
        params.flag(ParamId::padHold) || (params.flag(ParamId::padTouch) && params.flag(ParamId::touchPlay));

    const bool memberGate = fingers_.playing();
    if (fingers_.engaged && !memberGate && (gateOpen_ || padDrone || envLevel_ < kSilentEnvelope)) {
        fingers_.engaged = false;
        // Pad or ordinary keys take over the bank. Never revive a discarded tail.
        fingers_.lanes = {};
        voiceRampPrimed_ = false;
    }
    const bool keyboard = fingers_.engaged;
    const double smoothFast = hba::dsp::onePoleCoef(0.008, invSr);
    const double smoothPad = hba::dsp::onePoleCoef(0.014, invSr);
    const double voicePitchCoef = hba::dsp::onePoleCoef(0.0022, invSr);
    const double fdnLpCoef = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 5400.0), invSr);
    const double fdnHpCoef = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 155.0), invSr);

    const double ctrlDt = invSr * kControlInterval;
    const double ctrlCoef55ms = hba::dsp::onePoleCoef(0.055, ctrlDt);
    const double ctrlCoef10ms = hba::dsp::onePoleCoef(0.010, ctrlDt);
    const double ctrlCoef12ms = hba::dsp::onePoleCoef(0.012, ctrlDt);
    const double ctrlCoef15ms = hba::dsp::onePoleCoef(0.015, ctrlDt);
    const int mpeThrottleSamples = std::max(64, static_cast<int>(sr * 0.0025));

    // The modulators as set; each tick moves their destinations (speed, phase, depth...) by the routes.
    const ModConfigs baseModCfgs = modConfigs(params);
    bool anyModOn = false;
    for (const auto& cfg : baseModCfgs)
        anyModOn = anyModOn || cfg.on;
    int activeRoutes = 0;
    for (const auto& route : routes_)
        activeRoutes += route.active() ? 1 : 0;

    // Control values refreshed on sample 0 and every kControlInterval samples.
    double curSpiralPos = 0.0;
    double curBarPhase = 0.0;
    double curMorph = static_cast<double>(params[ParamId::morph]);
    double curBellWidth = static_cast<double>(params[ParamId::bellWidth]);
    double curDrive = static_cast<double>(params[ParamId::drive]);
    double curSpace = static_cast<double>(params[ParamId::space]);
    double curFilterHz = static_cast<double>(params[ParamId::filterHz]);
    double curFormantRatio = 2.0;
    double curRevMix = 0.0;
    double curBellCenter = static_cast<double>(params[ParamId::bellCenter]);
    double curBellLog2 = 8.32;
    double curRissetGate = static_cast<double>(params[ParamId::rissetGate]);
    double voidShimmerAmt = 0.0;
    double cachedDetuneCt = -1.0e9;
    double cachedDetuneRatio = 1.0;
    std::array<double, kVoiceCount> targetVoicePitches{};
    manifold::FilterCoefs filterCoefs{};
    manifold::DriveStage driveStage{};

    Params reportPlayed = params;
    ModSourceValues reportSources{};
    std::array<float, kModSlotCount> reportRoutes{};
    std::array<float, kModCount> reportModValue{};
    std::array<float, kModCount> reportModPhase{};
    ModConfigs reportCfgs = baseModCfgs;
    hba::dsp::LaneClock reportClock{};

    float blockPeakL = 0.0f;
    float blockPeakR = 0.0f;
    double blockRmsSum = 0.0;
    double blockLimiterGain = 1.0;
    double lastGateEnv = 1.0;
    double lastEffectiveBellLog2 = curBellLog2;
    double lastSpiralVel = 1.0;
    double lastPadAmt = 0.0;
    double lastRootMidi = rootMidiSmooth_.value();

    for (int i = 0; i < numSamples; ++i) {
        const double ppqNow = transport.playing ? (transport.ppq + static_cast<double>(i) * beatsPerSample) : freePpq_;
        if (!transport.playing)
            freePpq_ += beatsPerSample;
        lastTransportPpq_ = ppqNow;

        // The pad's engagement and coordinates are smoothed so engaging it does not click.
        const double padAmt = padActiveSmooth_.step(padEngaged ? 1.0 : 0.0, smoothPad);
        const double padX = padXSmooth_.step(targetPadX, smoothFast);
        const double padY = padYSmooth_.step(targetPadY, smoothFast);
        lastPadAmt = padAmt;

        const bool anyGate = gateOpen_ || padDrone || memberGate;
        if (anyGate && !gateWasOpen_ && !gateOpen_ && !memberGate)
            openNoteClock(); // the pad opened the gate: its drone is a note to the modulators
        gateWasOpen_ = anyGate;
        const double envTarget = memberGate ? fingers_.strength
                                 : anyGate  ? (gateOpen_ ? static_cast<double>(velocity_) : 0.92)
                                            : 0.0;
        const double envCoef = anyGate ? attackCoef_ : releaseCoef_;
        envLevel_ += envCoef * (envTarget - envLevel_);
        envUnit_ += envCoef * ((anyGate ? 1.0 : 0.0) - envUnit_);

        // Root MIDI note: MIDI keys always take priority; Drone/Touch anchors to the Root Key's octave 2.
        const double baseNoteMidi = keyboard    ? fingers_.anchor
                                    : gateOpen_ ? static_cast<double>(currentNote_)
                                                : static_cast<double>(36 + rootPc);
        const double targetRootMidi = baseNoteMidi + static_cast<double>(pitchBendSt_);
        const double rootMidi = keyboard ? targetRootMidi : rootMidiSmooth_.step(targetRootMidi, glideCoef_);
        lastRootMidi = rootMidi;

        // Sample-rate loop cycle integrator (bar-locked while the pad is not moving it)
        const double relPpq = retrig ? std::max(0.0, ppqNow - retrigPpq_.value_or(0.0)) : ppqNow;
        const double rawCycles = (relPpq / loopBeats) + phaseOffset;
        double dCycle = 0.0;
        if (!hasPrevLoopCycles_ || std::abs(rawCycles - prevLoopCycles_) > 0.25) {
            prevLoopCycles_ = rawCycles;
            hasPrevLoopCycles_ = true;
        } else {
            dCycle = rawCycles - prevLoopCycles_;
            prevLoopCycles_ = rawCycles;
        }

        const double curVel = spiralVelSmooth_.step(targetSpiralVel_, smoothFast);
        lastSpiralVel = curVel;
        if (padAmt > pad::kEngaged && (padProg == PadProgram::spiral || padProg == PadProgram::mobius)) {
            if (mode == Mode::spiral)
                padSpiralOffset_ += (curVel - 1.0) * dCycle;
            else if (mode == Mode::mobius)
                padMobiusOffset_ += (curVel - 1.0) * dCycle;
        }

        // Spiral's bank moves every sample (the loop's phase with the pad's offset).
        {
            const double cycles = rawCycles + padSpiralOffset_;
            curBarPhase = hba::dsp::frac(cycles);
            curSpiralPos = spiralDir == SpiralDir::rise   ? cycles
                           : spiralDir == SpiralDir::fall ? -cycles
                                                          : 0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * curBarPhase);
        }

        // The modulators' clocks: the host's position, the note's time since it opened the gate (quarters and
        // seconds), a free-running count, and the note time of the release.
        const double noteSec = static_cast<double>(noteSamples_) * invSr;
        // The note's time in quarters, counted sample by sample at the tempo of each: a tempo change moves it on at
        // the new tempo, it never rescales the time already played.
        const double notePpq = notePpq_;
        const double freeSec = static_cast<double>(freeSamples_) * invSr;
        if (!anyGate && releasePpq_ < 0.0)
            releasePpq_ = notePpq;
        ++noteSamples_;
        notePpq_ += beatsPerSample;
        ++freeSamples_;

        // Every control tick: the sources, the modulators, the routes, the pad's world, the smoothed targets, the
        // chord and the filter's coefficients.
        if ((i & (kControlInterval - 1)) == 0) {
            const int rampSteps = std::min(kControlInterval, numSamples - i);
            const bool lastTick = i + kControlInterval >= numSamples;

            ModSourceValues src{};
            src[static_cast<std::size_t>(ModSource::ampEnv)] = std::clamp(envUnit_, 0.0, 1.0);
            src[static_cast<std::size_t>(ModSource::velocity)] =
                keyboard ? fingers_.strength : static_cast<double>(velocity_);
            src[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(baseNoteMidi);
            src[static_cast<std::size_t>(ModSource::wheel)] = static_cast<double>(modWheel_);
            src[static_cast<std::size_t>(ModSource::pressure)] = static_cast<double>(aftertouch_);
            src[static_cast<std::size_t>(ModSource::slide)] = (static_cast<double>(timbreCc_) - 0.5) * 2.0;
            src[static_cast<std::size_t>(ModSource::random)] = noteRandom_;
            src[static_cast<std::size_t>(ModSource::padX)] = padX;
            src[static_cast<std::size_t>(ModSource::padY)] = padY;
            for (int k = 0; k < kMacroCount; ++k)
                src[static_cast<std::size_t>(macroSource(k))] =
                    std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
            for (int m = 0; m < kModCount; ++m)
                src[static_cast<std::size_t>(modulatorSource(m))] = prevModSends_[static_cast<std::size_t>(m)];

            // Pass 1: the routes (the modulators' last sends among them) move the modulators' own settings.
            const hba::dsp::LaneClock clock{ppqNow, notePpq, freeSec, noteSec, releasePpq_, noteCounter_};
            ModConfigs liveCfgs = baseModCfgs;
            if (anyModOn || lastTick) {
                liveCfgs = runModulators(params, routes_, curves_, clock, src, modPlayback_);
                for (int m = 0; m < kModCount; ++m) {
                    const auto mi = static_cast<std::size_t>(m);
                    const double send = src[static_cast<std::size_t>(modulatorSource(m))];
                    prevModSends_[mi] = send;
                    if (lastTick) {
                        reportModValue[mi] = static_cast<float>(send);
                        reportModPhase[mi] = static_cast<float>(hba::dsp::resolveLanePhase(liveCfgs, m, clock));
                    }
                }
            } else {
                for (auto& x : prevModSends_)
                    x = 0.0;
            }

            // Pass 2: every route, then the pad's world.
            std::array<float, kModSlotCount> routeSends{};
            Params played = params;
            if (activeRoutes > 0)
                played = applySumsUnclamped(params, modSums(routes_, src, routeSends));
            const pad::Moves padMoves = pad::apply(padProg, padAmt, padX, padY, played);
            const double morphBeforeClamp = static_cast<double>(played[ParamId::morph]);
            clampDestinations(played);
            if (mode == Mode::mobius)
                played[ParamId::morph] = static_cast<float>(mobiusMorph(params, routes_, src, morphBeforeClamp));
            targetSpiralVel_ = padMoves.velocity;
            voidShimmerAmt = padMoves.shimmer;

            // The scenes' morph position: a key switch glides to its scene; Mobius turns with the loop (Auto-Morph)
            // or sits where Morph puts it; Copedent follows Morph, smoothed.
            const manifold::Position position =
                manifold::positionAt(played, rootMidi, rawCycles, padSpiralOffset_, padMobiusOffset_);
            if (useKeySwitch && keySwitchScene_ >= 0 && mode != Mode::spiral) {
                const double targetKS = static_cast<double>(keySwitchScene_) /
                                        static_cast<double>(mode == Mode::mobius ? kSceneCount : (kSceneCount - 1));
                curMorph = morphSmooth_.step(targetKS, ctrlCoef55ms);
            } else if (mode == Mode::mobius) {
                curMorph = position.morph;
                morphSmooth_.snap(curMorph);
                mobiusCycleOffset_ = position.mobiusCycle;
            } else {
                curMorph = morphSmooth_.step(position.morph, ctrlCoef10ms);
            }

            curBellWidth = static_cast<double>(played[ParamId::bellWidth]);
            curDrive = driveSmooth_.step(static_cast<double>(played[ParamId::drive]), ctrlCoef12ms);
            curSpace = spaceSmooth_.step(static_cast<double>(played[ParamId::space]), ctrlCoef15ms);
            if (curSpace <= kSpaceOff)
                clearHalo();
            curBellCenter = bellCenterSmooth_.step(static_cast<double>(played[ParamId::bellCenter]), ctrlCoef12ms);
            curBellLog2 = std::log2(curBellCenter);
            curFilterHz = filterSmooth_.step(static_cast<double>(played[ParamId::filterHz]), ctrlCoef10ms);
            curFormantRatio = manifold::formantRatio(curFilterHz);
            curRevMix = manifold::haloMix(curSpace, voidShimmerAmt);
            curRissetGate = static_cast<double>(played[ParamId::rissetGate]);
            filterCoefs = manifold::filterCoefs(filterModeChoice, curFilterHz,
                                                static_cast<double>(played[ParamId::filterRes]), curDrive, sr);
            driveStage = manifold::driveStage(driveModel, curDrive);

            targetSubAnchor_ = static_cast<double>(played[ParamId::subAnchor]);
            targetSubWarmth_ = static_cast<double>(played[ParamId::subWarmth]);
            targetDetuneCt_ = static_cast<double>(played[ParamId::detune]);
            targetWidth_ = static_cast<double>(played[ParamId::width]);
            targetOutGain_ = hba::dsp::dbToGain(static_cast<double>(played[ParamId::outputDb]));
            pulseWidth_ = static_cast<double>(played[ParamId::pulseWidth]);
            if (const double ms = static_cast<double>(played[ParamId::attackMs]); ms != attackMsCached_) {
                attackMsCached_ = ms;
                attackCoef_ = hba::dsp::onePoleCoef(manifold::attackTau(ms), invSr);
            }
            if (const double ms = static_cast<double>(played[ParamId::releaseMs]); ms != releaseMsCached_) {
                releaseMsCached_ = ms;
                releaseCoef_ = hba::dsp::onePoleCoef(manifold::releaseTau(ms), invSr);
            }
            if (const double ms = static_cast<double>(played[ParamId::glideMs]); ms != glideMsCached_) {
                glideMsCached_ = ms;
                glideCoef_ = hba::dsp::onePoleCoef(manifold::glideTau(ms), invSr);
            }
            if (const double hz = static_cast<double>(played[ParamId::subCutoff]); hz != subCutoffCached_) {
                subCutoffCached_ = hz;
                subSplitCoefs_ = hba::dsp::butterworth(hz, sr);
                subWarmthCoefs_ = hba::dsp::butterworth(manifold::subWarmthCutoffHz(hz), sr);
            }

            if (mode == Mode::spiral) {
                targetVoicePitches = manifold::spiralVoicePitches(played, rootMidi, curSpiralPos);
            } else {
                const MorphEval eval = manifold::chordPitches(played, matrix_, rootMidi, curMorph);
                targetVoicePitches = eval.pitches;
                const double cycleShift = mode == Mode::mobius ? static_cast<double>(mobiusCycleOffset_) * 12.0 : 0.0;
                for (int v = 0; v < kVoiceCount; ++v) {
                    const auto vi = static_cast<std::size_t>(v);
                    // A played key supplies its own absolute pitch. Ramp only the lane's
                    // movement so that changing the root or master bend never moves it twice.
                    const double targetP = targetVoicePitches[vi] + cycleShift - (keyboard ? rootMidi : 0.0);
                    if (!voiceRampPrimed_) {
                        voicePitchRamp_[vi].snap(targetP);
                        voicePitchSmooth_[vi].snap(targetP);
                    } else {
                        voicePitchRamp_[vi].to(targetP, rampSteps);
                    }
                }
                voiceRampPrimed_ = true;
            }

            // MPE Lower Zone MIDI output at throttled intervals: the voices as they sound, Möbius' whole turns included
            // (as the dragged MIDI file and the telemetry have them), so a turn bends on instead of jumping back.
            if (mpeOut != nullptr && mpeEnabled && !keyboard) {
                mpeThrottleCounter_ -= kControlInterval;
                if (mpeThrottleCounter_ <= 0 || !anyGate) {
                    std::array<double, kVoiceCount> mpePitches = targetVoicePitches;
                    if (mode == Mode::mobius)
                        for (auto& pitch : mpePitches)
                            pitch += 12.0 * static_cast<double>(mobiusCycleOffset_);
                    updateMpeVoices(*mpeOut, i, mpePitches, envLevel_ > 1e-4 && anyGate, mpeRangeSt,
                                    std::clamp(std::log2(curFilterHz / 120.0) / std::log2(16000.0 / 120.0), 0.0, 1.0));
                    mpeThrottleCounter_ = mpeThrottleSamples;
                }
            } else if (mpeOut != nullptr && !mpeEnabled) {
                emitMpeAllNotesOff(*mpeOut, i);
            }

            if (lastTick) {
                // As played: the smoothed values where the engine smooths, wrapping destinations wrapped.
                played[ParamId::drive] = static_cast<float>(curDrive);
                played[ParamId::space] = static_cast<float>(curSpace);
                played[ParamId::bellCenter] = static_cast<float>(curBellCenter);
                played[ParamId::filterHz] = static_cast<float>(curFilterHz);
                if (mode == Mode::copedent)
                    played[ParamId::morph] = static_cast<float>(curMorph);
                // The modulators' own settings as they ran this tick (moved by the routes' previous sends): the
                // phase wrapped into range, Speed in the step it plays.
                for (int m = 0; m < kModCount; ++m) {
                    const auto& cfg = liveCfgs[static_cast<std::size_t>(m)];
                    played[modParam(m, ModField::phase)] = static_cast<float>(cfg.phaseDeg);
                    played[modParam(m, ModField::depth)] = static_cast<float>(cfg.depth);
                    played[modParam(m, ModField::hz)] = static_cast<float>(cfg.hz);
                    played[modParam(m, ModField::sustain)] = static_cast<float>(cfg.sustain);
                    played[modParam(m, ModField::speed)] = static_cast<float>(hba::dsp::laneSpeedStep(cfg.speed));
                    played[modParam(m, ModField::swing)] = static_cast<float>(cfg.swing);
                }
                reportPlayed = played;
                reportSources = src;
                reportRoutes = routeSends;
                reportCfgs = liveCfgs;
                reportClock = clock;
            }
        }

        const double subAnchor = subAnchorSmooth_.step(targetSubAnchor_, smoothFast);
        const double outGain = outputGainSmooth_.step(targetOutGain_, smoothFast);
        const double effDetuneCt = detuneSmooth_.step(targetDetuneCt_, smoothFast);
        const double effWidth = widthSmooth_.step(targetWidth_, smoothFast);
        if (std::abs(effDetuneCt - cachedDetuneCt) > 1.0e-9) {
            cachedDetuneRatio = std::pow(2.0, (effDetuneCt * 0.5) / 1200.0);
            cachedDetuneCt = effDetuneCt;
        }
        const double detuneRatio = cachedDetuneRatio;

        // Drain FDN reverb + chorus + oversampler + limiter lookahead buffers before sleeping, for the most Space the
        // tail has had: the lines ring on when it is turned down.
        if (envLevel_ < kSilentEnvelope && !anyGate) {
            tailDrainSamples_ =
                std::max(tailDrainSamples_, latencySamples() + static_cast<int>(spaceDrainSeconds(curSpace) * sr));
            if (silentTailSamples_ >= tailDrainSamples_) {
                outL[i] = 0.0f;
                outR[i] = 0.0f;
                continue;
            }
            ++silentTailSamples_;
        } else {
            silentTailSamples_ = tailDrainSamples_ = 0;
        }

        double sumBodyL = 0.0;
        double sumBodyR = 0.0;
        double sumSub = 0.0;

        const ModeRenderArgs modeArgs{
            sr,
            invSr,
            rootMidi,
            curSpiralPos,
            ratioSemi,
            spiralChord,
            curBellCenter,
            curBellWidth,
            detuneRatio,
            effWidth,
            voicePitchCoef,
            timbre,
            curFormantRatio,
            manifold::foldAmount(curDrive),
            pulseWidth_,
            i == numSamples - 1,
            curBellLog2,
            spiralChordRatio,
        };
        if (keyboard) {
            renderFingers(mode, modeArgs, sumBodyL, sumBodyR, sumSub);
            if (mpeOut && mpeEnabled && --mpeThrottleCounter_ <= 0) {
                std::array<double, kVoiceCount> pitches{};
                for (std::size_t j = 0; j < pitches.size(); ++j)
                    pitches[j] = fingers_.lanes[j].pitch.value();
                updateMpeVoices(*mpeOut, i, pitches, memberGate, mpeRangeSt, 0.5);
                mpeThrottleCounter_ = mpeThrottleSamples;
            }
        } else if (mode == Mode::spiral)
            renderSpiralSample(modeArgs, sumBodyL, sumBodyR, sumSub, lastEffectiveBellLog2);
        else if (mode == Mode::copedent)
            renderCopedentSample(modeArgs, sumBodyL, sumBodyR, sumSub);
        else
            renderMobiusSample(modeArgs, sumBodyL, sumBodyR, sumSub);

        // Split the stereo body (above Sub X-Over) from the mono Sub-Anchor (below it) with LR4s.
        double bodyL = bodyHpL_.process(subSplitCoefs_, sumBodyL);
        double bodyR = bodyHpR_.process(subSplitCoefs_, sumBodyR);
        double subMono = subLp_.process(subSplitCoefs_, sumSub) * subAnchor;
        // Sub Warmth fades its saturated, low-passed path in over its first 5% rather than switching it in, and the
        // low-pass always runs, so sweeping warmth up from zero (the Abyss pad) cannot click.
        {
            const double subWarmth = subWarmthSmooth_.step(targetSubWarmth_, smoothFast);
            const double warmed = manifold::subWarmthSaturate(subMono, subWarmth);
            const double warmedLp = subWarmthLp_.lowpass(subWarmthCoefs_, warmed);
            const double blend = subWarmth * manifold::kSubWarmthFadeIn;
            subMono = blend >= 1.0 ? warmedLp : subMono + blend * (warmedLp - subMono);
        }

        // Oversampled ADAA2 shaper on the stereo body (constant latency)
        {
            const int osN = oversamplerL_.factor();
            const auto runChannel = [&](double inVal, hba::dsp::Oversampler& os,
                                        hba::dsp::MultiShaperAdaa2& shaper) noexcept HBA_NONBLOCKING {
                std::array<float, 8> upBuf{};
                os.up(static_cast<float>(inVal), upBuf.data());
                for (int s = 0; s < osN; ++s) {
                    const auto si = static_cast<std::size_t>(s);
                    upBuf[si] =
                        static_cast<float>(manifold::driveSample(shaper, driveStage, static_cast<double>(upBuf[si])));
                }
                return static_cast<double>(os.down(upBuf.data()));
            };
            bodyL = runChannel(bodyL, oversamplerL_, shaperL_);
            bodyR = runChannel(bodyR, oversamplerR_, shaperR_);
        }

        // The filter (eight modes; FreqShift shifts the two channels opposite ways)
        bodyL = filterL_.process(filterCoefs, bodyL, 1.0, hilbertCoefs_);
        bodyR = filterR_.process(filterCoefs, bodyR, -1.0, hilbertCoefs_);

        // The Risset accelerando gate, before Space so the halo rings out between gated stabs.
        const double gateGain = manifold::rissetGateGain(curRissetGate, curBarPhase);
        lastGateEnv = gateGain;

        const double bodyEnvelope = keyboard ? 1.0 : envLevel_;
        const double gatedBodyL = bodyL * gateGain * bodyEnvelope;
        const double gatedBodyR = bodyR * gateGain * bodyEnvelope;

        // Upper-band stereo dimension chorus + 4-tap Hadamard FDN reverb (above Sub X-Over only)
        double wetSpaceL = gatedBodyL;
        double wetSpaceR = gatedBodyR;
        {
            spaceBufL_[static_cast<std::size_t>(spaceWritePos_)] = gatedBodyL;
            spaceBufR_[static_cast<std::size_t>(spaceWritePos_)] = gatedBodyR;
            spaceLfo1_ = hba::dsp::frac(spaceLfo1_ + 0.29 * invSr);
            spaceLfo2_ = hba::dsp::frac(spaceLfo2_ + 0.47 * invSr);
            spaceLfo3_ = hba::dsp::frac(spaceLfo3_ + 0.73 * invSr);

            if (curSpace > kSpaceOff) {
                haloHolds_ = true;
                const auto readDelay = [&](const std::array<double, kSpaceBufSize>& buf,
                                           double delaySamples) noexcept HBA_NONBLOCKING {
                    const double d = std::clamp(delaySamples, 2.0, static_cast<double>(kSpaceBufSize - 4));
                    const double readPos = static_cast<double>(spaceWritePos_) - d;
                    const double wrapped = readPos < 0.0 ? readPos + static_cast<double>(kSpaceBufSize) : readPos;
                    const int i0 = static_cast<int>(wrapped) & kSpaceBufMask;
                    const int i1 = (i0 + 1) & kSpaceBufMask;
                    const double frac = wrapped - std::floor(wrapped);
                    return buf[static_cast<std::size_t>(i0)] +
                           frac * (buf[static_cast<std::size_t>(i1)] - buf[static_cast<std::size_t>(i0)]);
                };
                const double ms = sr * 0.001;
                const double s1 = std::sin(hba::dsp::kTwoPi * spaceLfo1_);
                const double s2 = std::sin(hba::dsp::kTwoPi * spaceLfo2_);
                const double s3 = std::sin(hba::dsp::kTwoPi * spaceLfo3_);
                const double chL = 0.42 * readDelay(spaceBufL_, (7.5 + 3.2 * s1) * ms) +
                                   0.38 * readDelay(spaceBufR_, (14.2 + 4.1 * s2) * ms) +
                                   0.26 * readDelay(spaceBufL_, (21.5 + 2.8 * s3) * ms);
                const double chR = 0.42 * readDelay(spaceBufR_, (8.1 - 3.2 * s1) * ms) +
                                   0.38 * readDelay(spaceBufL_, (15.4 - 4.1 * s2) * ms) +
                                   0.26 * readDelay(spaceBufR_, (22.8 - 2.8 * s3) * ms);

                constexpr std::array<double, kFdnLines> kLfoHz{0.19, 0.27, 0.34, 0.43};
                std::array<double, kFdnLines> tap{};
                for (int j = 0; j < kFdnLines; ++j) {
                    const auto ji = static_cast<std::size_t>(j);
                    const auto& buf = fdnBuf_[ji];
                    const int len = static_cast<int>(buf.size());
                    if (len == 0)
                        continue;
                    fdnLfo_[ji] = hba::dsp::frac(fdnLfo_[ji] + kLfoHz[ji] * invSr);
                    const double modSamp = kFdnModulationMs * ms * std::sin(hba::dsp::kTwoPi * fdnLfo_[ji]);
                    const double baseD = static_cast<double>(fdnDelaySamples_[ji]) + modSamp;
                    double rpos = static_cast<double>(fdnPos_[ji]) - baseD;
                    if (rpos < 0.0)
                        rpos += static_cast<double>(len);
                    const int i0 = static_cast<int>(rpos) % len;
                    const int i1 = (i0 + 1) % len;
                    const double fr = rpos - std::floor(rpos);
                    double v = buf[static_cast<std::size_t>(i0)] +
                               fr * (buf[static_cast<std::size_t>(i1)] - buf[static_cast<std::size_t>(i0)]);
                    // Warm loop damping (keeps the tail silky, without sub mud)
                    fdnLp_[ji] += fdnLpCoef * (v - fdnLp_[ji]);
                    fdnHp_[ji] += fdnHpCoef * (fdnLp_[ji] - fdnHp_[ji]);
                    tap[ji] = fdnLp_[ji] - fdnHp_[ji];
                }

                // Orthogonal 4x4 Hadamard matrix (0.5 * H4): norm-preserving diffusion
                const double h0 = 0.5 * (tap[0] + tap[1] + tap[2] + tap[3]);
                const double h1 = 0.5 * (tap[0] - tap[1] + tap[2] - tap[3]);
                const double h2 = 0.5 * (tap[0] + tap[1] - tap[2] - tap[3]);
                const double h3 = 0.5 * (tap[0] - tap[1] - tap[2] + tap[3]);

                const double fb = manifold::haloFeedback(curSpace, voidShimmerAmt);
                const std::array<double, kFdnLines> inject{
                    gatedBodyL * 0.55 + chL * 0.25,
                    gatedBodyR * 0.55 + chR * 0.25,
                    (gatedBodyL - gatedBodyR) * 0.35 + chR * 0.20,
                    (gatedBodyL + gatedBodyR) * 0.32 - chL * 0.20,
                };
                const std::array<double, kFdnLines> fbVec{h0, h1, h2, h3};
                for (int j = 0; j < kFdnLines; ++j) {
                    const auto ji = static_cast<std::size_t>(j);
                    const int len = static_cast<int>(fdnBuf_[ji].size());
                    if (len == 0)
                        continue;
                    fdnBuf_[ji][static_cast<std::size_t>(fdnPos_[ji])] = inject[ji] + fb * fbVec[ji];
                    fdnPos_[ji] = (fdnPos_[ji] + 1 == len) ? 0 : fdnPos_[ji] + 1;
                }

                const double revL = 0.58 * (tap[0] + tap[2]) + 0.24 * (tap[1] - tap[3]);
                const double revR = 0.58 * (tap[1] + tap[3]) + 0.24 * (tap[2] - tap[0]);
                const double chMix = curSpace * 0.42;
                const double revMix = curRevMix;
                wetSpaceL = gatedBodyL * (1.0 - chMix * 0.28) + chL * chMix + revL * revMix;
                wetSpaceR = gatedBodyR * (1.0 - chMix * 0.28) + chR * chMix + revR * revMix;
            }
            spaceWritePos_ = (spaceWritePos_ + 1) & kSpaceBufMask;
        }

        const double subOut = subMono * (0.75 + 0.25 * gateGain) * envLevel_;
        double finalL = (wetSpaceL + subOut) * outGain;
        double finalR = (wetSpaceR + subOut) * outGain;

        finalL = dcL_.process(finalL);
        finalR = dcR_.process(finalR);

        if (!useLimiter)
            hba::dsp::softClipLinked(finalL, finalR, 0.88, 1.0);
        // The limiter's lookahead always runs (amount 0 when off) so the reported latency stays constant.
        limiter_.process(finalL, finalR, 0.944, useLimiter ? 1.0 : 0.0); // -0.5 dBFS sample-peak ceiling
        blockLimiterGain = std::min(blockLimiterGain, limiter_.gain());

        outL[i] = static_cast<float>(finalL);
        outR[i] = static_cast<float>(finalR);

        blockPeakL = std::max(blockPeakL, std::abs(outL[i]));
        blockPeakR = std::max(blockPeakR, std::abs(outR[i]));
        blockRmsSum += 0.5 * (finalL * finalL + finalR * finalR);
    }

    telemetry_.rootMidi = static_cast<float>(lastRootMidi);
    telemetry_.barPhase = static_cast<float>(curBarPhase);
    telemetry_.spiralPos = static_cast<float>(curSpiralPos);
    telemetry_.morphPos = static_cast<float>(curMorph);
    telemetry_.mobiusCycle = mobiusCycleOffset_;
    telemetry_.bpm = static_cast<float>(bpm);
    telemetry_.sampleRate = static_cast<float>(sr);
    telemetry_.gateLevel = static_cast<float>(lastGateEnv);
    telemetry_.sounding = envLevel_ > 1e-3;
    telemetry_.memberPerformance = keyboard;
    telemetry_.sinceNote = noteCounter_ > 0 ? static_cast<float>(static_cast<double>(noteSamples_) * invSr) : -1.0f;
    for (int v = 0; v < kVoiceCount; ++v) {
        const auto vi = static_cast<std::size_t>(v);
        const auto& f = fingers_.lanes[vi];
        telemetry_.memberChannels[vi] = f.channel;
        telemetry_.memberPressure[vi] = static_cast<float>(f.pressure);
        telemetry_.memberSlide[vi] = static_cast<float>(f.slide);
        telemetry_.voicePitches[vi] =
            keyboard
                ? static_cast<float>(f.pitch.value())
                : static_cast<float>(mode == Mode::spiral ? targetVoicePitches[vi] : voicePitchSmooth_[vi].value());
    }
    telemetry_.peakL = blockPeakL;
    telemetry_.peakR = blockPeakR;
    telemetry_.rmsLevel = static_cast<float>(std::sqrt(blockRmsSum / static_cast<double>(numSamples)));
    telemetry_.limiterGain = static_cast<float>(blockLimiterGain);
    telemetry_.gainReductionDb =
        static_cast<float>(std::max(0.0, -20.0 * std::log10(std::max(1.0e-6, blockLimiterGain))));
    telemetry_.effectiveBellHz = static_cast<float>(std::exp2(lastEffectiveBellLog2));
    telemetry_.spiralVel = static_cast<float>(lastSpiralVel);
    telemetry_.padAmount = static_cast<float>(lastPadAmt);
    telemetry_.keySwitchScene = useKeySwitch ? keySwitchScene_ : -1;

    telemetry_.played = reportPlayed.values;
    for (std::size_t s = 0; s < reportSources.size(); ++s)
        telemetry_.source[s] = static_cast<float>(reportSources[s]);
    telemetry_.route = reportRoutes;
    telemetry_.modValue = reportModValue;
    telemetry_.modPhase = reportModPhase;
    telemetry_.noteReleasePpq = reportClock.releasePpq;
    for (int m = 0; m < kModCount; ++m) {
        const auto mi = static_cast<std::size_t>(m);
        const auto time = hba::dsp::resolveLaneTime(reportCfgs, m);
        telemetry_.modTime[mi] = time;
        telemetry_.modClock[mi] = time.mode == ModMode::freeRun      ? reportClock.freeSec
                                  : time.mode == ModMode::freeRetrig ? reportClock.noteSec
                                  : time.mode == ModMode::sync       ? reportClock.hostPpq
                                                                     : reportClock.notePpq;
    }

    // The held notes (up to the 5 lowest), for Live Chord Capture.
    int heldCount = 0;
    for (int k = 0; k < 128 && heldCount < kVoiceCount; ++k) {
        if (keysDown_[static_cast<std::size_t>(k)] ||
            std::any_of(fingers_.lanes.begin(), fingers_.lanes.end(),
                        [k](const Finger& f) noexcept { return f.channel != 0 && f.down && f.note == k; }))
            telemetry_.heldNotes[static_cast<std::size_t>(heldCount++)] = k;
    }
    telemetry_.heldNoteCount = heldCount;
}

} // namespace tg
