// SPDX-License-Identifier: AGPL-3.0-or-later
#include "engine_impl.h"

namespace tf {

using namespace detail;

void Engine::Impl::prepare(double sampleRate, int oversampling) {
    fs = sampleRate;
    factor = effectiveOversampling(oversampling);
    fo = fs * factor;
    controlOs = kControlPeriodOs;
    controlBase = std::max(1, kControlPeriodOs / factor);
    controlOs = controlBase * factor;
    tickCoef = onePoleCoef(kSmoothSeconds, controlBase / fs);
    delayTickCoef = onePoleCoef(kDelaySmoothSeconds, controlBase / fs);
    foldMixStep = 1.0 / (kFoldCrossfadeSeconds * fo);

    decSub.prepare(factor);
    decL.prepare(factor);
    decR.prepare(factor);
    const int foldTargetRate = foldTargetFactor(sampleRate);
    localSub.prepare(factor, foldTargetRate);
    localA.prepare(factor, foldTargetRate);
    localB.prepare(factor, foldTargetRate);
    clip2xL.prepare();
    clip2xR.prepare();
    clip2xSub.prepare();
    clip2xMaster.prepare();
    decimatorDelayExact = measureDecimatorDelay(factor, foldTargetRate) + measureClipTripDelay();
    decimatorDelay = static_cast<int>(std::lround(decimatorDelayExact));

    feedback.prepare(static_cast<int>(std::ceil(kMaxFeedbackDelaySeconds * fo)));
    feedbackDc.prepare(5.0, fo);
    for (auto* tr : {&tractPreA, &tractPreB, &tractPostA, &tractPostB})
        tr->prepare(fo);
    filterRate = hba::dsp::FilterRate::make(fo);
    for (auto* f : {&filterPreA, &filterPreB, &filterPostA, &filterPostB})
        f->prepare(fo);
    for (auto* f2 : {&filter2PreA, &filter2PreB, &filter2PostA, &filter2PostB})
        f2->prepare(fo);
    stage2TubeA.prepare(fo);
    stage2TubeB.prepare(fo);
    crossFmCoef = 1.0 - std::exp(-kTwoPi * 12000.0 / std::max(fo, 1000.0));
    unvRateScale = std::sqrt(std::max(fo, 1000.0) / 192000.0);
    foldA.prepare(fo * localA.factor());
    foldB.prepare(fo * localB.factor());
    for (auto& ch : sculptA)
        ch.prepare(fo);
    for (auto& ch : sculptB)
        ch.prepare(fo);
    dimension.prepare(fs);
    squash.prepare(fs);
    limiter.prepare(fs, kGrowlLimiterReleaseSeconds);
    subLimiter.prepare(fs);
    subPeakHold.prepare(static_cast<int>(std::lround(kSubHoldSeconds * fs)));
    subEnvelopeRelease = onePoleCoef(kSubReleaseSeconds, 1.0 / fs);
    gate.prepare(fs);
    filterEnv.prepare(fs);
    punch.prepare(fs);
    gateDelay.prepare(decimatorDelay);
    reset();
}

// Group delay at DC of the 4x trip + pass-0 ADAA1 linear delay around the growl clipper, base samples.
double Engine::Impl::measureClipTripDelay() {
    ClipTrip t;
    t.prepare();
    double halfDelay = 0.0;
    double moment = 0.0, sum = 0.0;
    for (int n = 0; n < 4096; ++n) {
        float buf[ClipTrip::kFactor];
        t.up(n == 0 ? 1.0f : 0.0f, buf);
        for (std::size_t k = 0; k < ClipTrip::kFactor; ++k) {
            const double v = buf[k];
            buf[k] = static_cast<float>(0.5 * (v + halfDelay));
            halfDelay = v;
        }
        const double y = t.down(buf);
        moment += n * y;
        sum += y;
    }
    return sum != 0.0 ? moment / sum : 0.0;
}

// Group delay at DC of the sub's trip (local oversampler, then decimator),
// which the growl shares by construction, in base-rate samples.
double Engine::Impl::measureDecimatorDelay(int factor, int foldTargetRate) {
    Decimator d;
    d.prepare(factor);
    LocalOversampler local;
    local.prepare(factor, foldTargetRate);
    std::array<float, kMaxOversampling> buf{}, scratch{};
    double moment = 0.0, sum = 0.0;
    float delay1 = 0.0f;
    for (int n = 0; n < 4096; ++n) {
        for (int j = 0; j < factor; ++j) {
            local.up(n == 0 && j == 0 ? 1.0f : 0.0f, scratch.data());
            for (int k = 0; k < local.factor(); ++k) {
                const float prev = delay1;
                delay1 = scratch[static_cast<std::size_t>(k)];
                scratch[static_cast<std::size_t>(k)] = prev;
            }
            buf[static_cast<std::size_t>(j)] = local.down(scratch.data());
        }
        const double y = d.process(buf.data());
        moment += n * y;
        sum += y;
    }
    return sum != 0.0 ? moment / sum : 0.0;
}

void Engine::Impl::resetDsp() noexcept TF_NONBLOCKING {
    decSub.reset();
    decL.reset();
    decR.reset();
    localSub.reset();
    localA.reset();
    localB.reset();
    clip2xL.reset();
    clip2xR.reset();
    clip2xSub.reset();
    clip2xMaster.reset();
    growlClipAdaa.reset();
    subClipHalfDelay = 0.0;
    masterClipHalfDelay = 0.0;
    feedback.clear();
    feedbackDc.reset();
    feedbackLp.reset();
    tractPreA.reset();
    tractPreB.reset();
    tractPostA.reset();
    tractPostB.reset();
    tractModeXfade = 1.0;
    foldA.reset();
    foldB.reset();
    subFoldDelay = 0.0f;
    filterPreA.reset(0x23456789u);
    filterPreB.reset(0x67892345u);
    filterPostA.reset(0x3456789au);
    filterPostB.reset(0x789a3456u);
    filter2PreA.reset(0x456789abu);
    filter2PreB.reset(0x89ab4567u);
    filter2PostA.reset(0x56789abcu);
    filter2PostB.reset(0x9abc5678u);
    f1c = {};
    f2cFrom = {};
    f2cTo = {};
    stage2TubeA.reset();
    stage2TubeB.reset();
    topA.reset();
    topB.reset();
    filterXfade = 1.0;
    filter2Xfade = 1.0;
    splitPreStateA = splitPreStateB = 0.0;
    splitPostStateA = splitPostStateB = 0.0;
    preActive = topActive = false;
    tractPreActive = tractPostActive = false;
    tractPreSnap = tractPostSnap = true;
    fbActive = bypassSubActive = masterTapActive = false;
    prevVoiceA = prevVoiceB = 0.0;
    unvRngA = 0x12345678u;
    unvRngB = 0x87654321u;
    unvFilterA.reset();
    unvFilterB.reset();
    airL.reset();
    airR.reset();
    weightA.reset();
    weightB.reset();
    for (auto& ch : sculptA)
        ch.reset();
    for (auto& ch : sculptB)
        ch.reset();
    sculptSlot = 0;
    sculptXfadeMix = 1.0;
    growlHpL.reset();
    growlHpR.reset();
    sideHp.reset();
    sideHp2.reset();
    sideHpPost.reset();
    for (auto& pass : postClipHp)
        for (auto& f : pass)
            f.reset();
    midAp.reset();
    midApPost.reset();
    chorusSplit.reset();
    chorusSideHp.reset();
    chorusSideHp2.reset();
    dimension.reset();
    cleanHalfDelayL = cleanHalfDelayR = 0.0;
    fuseClipActive = false;
    subLp.reset();
    squash.reset();
    limiter.reset();
    subLimiter.reset();
    subPeakHold.reset();
    subEnvelope = 0.0;
    gateDelay.clear();
    foldMix = 1.0;
}

void Engine::Impl::reset() noexcept TF_NONBLOCKING {
    resetDsp();
    gate.reset();
    filterEnv.reset();
    punch.reset();
    notes.clear();
    physicalNotes.clear();
    sustainDown = false;
    hasPlayedNote = false;
    pendingNote = -1;
    pendingVelocity = 1.0;
    noteVelocity = 1.0;
    phaseMaster = phaseSubHalf = phaseA = phaseB = phaseLockA = phaseLockB = 0.0;
    driftPhaseA = 0.13;
    driftPhaseB = 0.67;
    resetStacks();
    for (auto& s : smooth)
        s.reset();
    for (auto& s : destSmooth)
        s.reset();
    for (auto& s : modSmooth)
        s.reset();
    for (auto& s : sourceSmooth)
        s.reset();
    effPrimed = false;
    ui = ModulationState{};
    envelopeSet = {};
    filterEnvSet = {};
    cycleSmooth.reset();
    for (auto& g : sculptGainSmooth)
        g.reset();
    bendTarget = 0.0;
    bendRange = kBendRange;
    wheelTarget = slideTarget = pressureTarget = 0.0;
    noteCount = noteSeed = 0;
    noteRandom = 0.0;
    releasedAt = -1;
    snapNext = true;
    countdown = 0;
    idle = true;
    silentCount = 0;
    wasPlaying = false;
    sinceAnchor = sinceNoteStart = freeSamples = 0;
    uiFreeSec = uiNoteSec = 0.0;
    grDb = 0.0f;
}

void Engine::Impl::wake() noexcept TF_NONBLOCKING {
    if (!idle)
        return;
    idle = false;
    silentCount = 0;
    countdown = 0;
    snapNext = true;
}

// A note that starts from silence or after the stack emptied.
void Engine::Impl::startNote(int note, double velocity) noexcept TF_NONBLOCKING {
    if (pendingNote >= 0) {
        pendingNote = note;
        pendingVelocity = velocity;
        return;
    }
    if (phaseResetOn && !idle && gate.value() > 0.0) {
        gate.fade();
        pendingNote = note;
        pendingVelocity = velocity;
        return;
    }
    wake();
    beginNote(note, velocity);
}

void Engine::Impl::beginNote(int note, double velocity) noexcept TF_NONBLOCKING {
    if (phaseResetOn) {
        phaseMaster = phaseSubHalf = phaseA = phaseB = phaseLockA = phaseLockB = 0.0;
        prevVoiceA = prevVoiceB = 0.0;
        driftPhaseA = 0.13;
        driftPhaseB = 0.67;
        unvRngA = 0x12345678u ^ (static_cast<std::uint32_t>(note) * 0x9e3779b9u);
        unvRngB = 0x87654321u ^ (static_cast<std::uint32_t>(note) * 0x7f4a7c15u);
        resetStacks();
    }
    noteVelocity = std::clamp(velocity, 0.01, 1.0);
    sourceSmooth[velSm].snap(noteVelocity);
    ++noteCount;
    noteSeed = laneHash(static_cast<std::uint32_t>(note) * 0x9e3779b9U + noteCount);
    noteRandom = static_cast<double>(laneHash(noteSeed ^ 0x68e31da4U)) / 2147483647.5 - 1.0;
    releasedAt = -1;
    punch.trigger(0.4 + 0.6 * noteVelocity);
    if (glideModeCur == GlideMode::always && hasPlayedNote && glideMs > 0.05)
        glide.glideTo(note, glideMs * 1e-3 * fs);
    else
        glide.jump(note);
    hasPlayedNote = true;
    sinceNoteStart = 0;
    if (!snapNext)
        retargetPitchNow();
    gate.open();
    filterEnv.open();
}

// Legato ties a note played over a held one: it glides there and nothing restarts. Mono starts every
// note afresh, held keys or not: the amp envelope, Punch and the note clock (Retrig, One-Shot and Free R
// lanes) restart, and with Phase reset on the phases reset after the 1 ms fade. Portamento Always
// glides into it; Legato portamento only glides between tied notes, so a Mono note lands on pitch.
// Either way, releasing the sounding key returns to the previous held one as a tie.
void Engine::Impl::noteOn(int note, float velocity) noexcept TF_NONBLOCKING {
    note = std::clamp(note, 0, 127);
    const double vel = std::clamp(static_cast<double>(velocity), 0.01, 1.0);
    physicalNotes.push(note);
    const bool tied = !notes.empty() && pendingNote < 0 && playModeCur == PlayMode::legato;
    notes.push(note);
    if (tied) {
        noteVelocity = vel;
        glide.glideTo(note, glideMs * 1e-3 * fs);
        hasPlayedNote = true;
    } else {
        startNote(note, vel);
    }
}

void Engine::Impl::noteOff(int note) noexcept TF_NONBLOCKING {
    note = std::clamp(note, 0, 127);
    physicalNotes.remove(note);
    if (sustainDown)
        return;
    const bool wasTop = notes.top() == note;
    if (!notes.remove(note))
        return;
    if (notes.empty()) {
        if (pendingNote >= 0)
            pendingNote = -1; // the fade runs out, nothing follows
        else
            release();
    } else if (wasTop) {
        if (pendingNote >= 0)
            pendingNote = notes.top();
        else
            glide.glideTo(notes.top(), glideMs * 1e-3 * fs);
    }
}

void Engine::Impl::sustain(bool down) noexcept TF_NONBLOCKING {
    if (down == sustainDown)
        return;
    sustainDown = down;
    if (sustainDown)
        return;
    const int prevTop = notes.top();
    notes = physicalNotes;
    if (notes.empty()) {
        if (pendingNote >= 0)
            pendingNote = -1;
        else
            release();
    } else if (notes.top() != prevTop) {
        if (pendingNote >= 0)
            pendingNote = notes.top();
        else
            glide.glideTo(notes.top(), glideMs * 1e-3 * fs);
    }
}

void Engine::Impl::allNotesOff() noexcept TF_NONBLOCKING {
    notes.clear();
    physicalNotes.clear();
    sustainDown = false;
    hasPlayedNote = false;
    pendingNote = -1;
    if (gate.stage() != Gate::Stage::fade)
        release();
}

// The note ends: the amp & Env 2 envelopes release, and so do the modulators in Envelope mode.
void Engine::Impl::release() noexcept TF_NONBLOCKING {
    gate.close();
    filterEnv.close();
    if (releasedAt < 0)
        releasedAt = sinceNoteStart;
}

// Cycles per oversampled sample. The voices sit at f0 x ratio, detuned in
// cents (plus gentle slow analog drift), or with Beat lock offset by a constant
// number of Hz, so every partial of a voice moves by the same amount.
void Engine::Impl::pitchIncrements(double& master, double& a, double& b) const noexcept TF_NONBLOCKING {
    const double punchSt = e(ParamId::punchAmt) * punch.value();
    const double f0 = midiToHz(glide.current() + static_cast<double>(octaveSt) + sm(bend) + punchSt);
    const double beat = e(ParamId::beat);
    const double driftAmt = e(ParamId::drift);
    const double driftA = 3.8 * driftAmt * std::sin(kTwoPi * driftPhaseA);
    const double driftB = 3.8 * driftAmt * std::sin(kTwoPi * driftPhaseB);
    master = f0 / fo;
    if (beatLockOn) {
        const double delta = beatLockHz(anchorBpmOrCurrent(), beat);
        const auto share = beatLockShares(e(ParamId::aDetune), e(ParamId::bDetune));
        const double minHz = std::max(8.0, 0.25 * f0);
        const double aHz = std::max(minHz, (f0 * e(ParamId::aRatio) + delta * share.a) * std::exp2(driftA / 1200.0));
        const double bHz = std::max(minHz, (f0 * e(ParamId::bRatio) + delta * share.b) * std::exp2(driftB / 1200.0));
        a = aHz / fo;
        b = bHz / fo;
        return;
    }
    const auto detA = feel::detuneCents(static_cast<float>(e(ParamId::aDetune)), static_cast<float>(beat)) + driftA;
    const auto detB = feel::detuneCents(static_cast<float>(e(ParamId::bDetune)), static_cast<float>(beat)) + driftB;
    a = master * e(ParamId::aRatio) * std::exp2(detA / 1200.0);
    b = master * e(ParamId::bRatio) * std::exp2(detB / 1200.0);
}

// A new note starts at pitch: jump the pitch ramps instead of waiting for
// the next control point.
void Engine::Impl::retargetPitchNow() noexcept TF_NONBLOCKING {
    double m, a, b;
    pitchIncrements(m, a, b);
    os[incMaster].snap(m);
    os[incA].snap(a);
    os[incB].snap(b);
    os[incLockA].snap(m * e(ParamId::aRatio));
    os[incLockB].snap(m * e(ParamId::bRatio));
}

// The modulators' clock at `samplesAhead` base samples from now: the host
// position while playing, else the time since the note started.
double Engine::Impl::modPpqAhead(long long samplesAhead) const noexcept TF_NONBLOCKING {
    return playing ? anchorPpq + static_cast<double>(sinceAnchor + samplesAhead) * qps
                   : static_cast<double>(sinceNoteStart + samplesAhead) * qps;
}

double Engine::Impl::notePpqAhead(long long samplesAhead) const noexcept TF_NONBLOCKING {
    return static_cast<double>(sinceNoteStart + samplesAhead) * qps;
}

double Engine::Impl::freeSecAhead(long long samplesAhead) const noexcept TF_NONBLOCKING {
    return static_cast<double>(freeSamples + samplesAhead) / fs;
}

double Engine::Impl::noteSecAhead(long long samplesAhead) const noexcept TF_NONBLOCKING {
    return static_cast<double>(sinceNoteStart + samplesAhead) / fs;
}

void Engine::Impl::prepareModulation(const Params& p) noexcept TF_NONBLOCKING {
    // The parameter snapshot is constant for this call. Wrapped targets still depend on the
    // previous smoothed value, and routed lane fields on the previous period's sends.
    mods = modConfigs(p);
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        destTargets[d] = modDomain(info, static_cast<double>(p[info.param]));
    }
}

void Engine::Impl::modTick(const Params& p, double c, bool snap, bool report) noexcept TF_NONBLOCKING {
    // Evaluated at the end of this control period.
    uiPpq = modPpqAhead(controlBase);
    uiNotePpq = notePpqAhead(controlBase);
    uiFreeSec = freeSecAhead(controlBase);
    uiNoteSec = noteSecAhead(controlBase);
    // A snap, or the first period after a reset: start from the values as set.
    const bool fresh = snap || !effPrimed;
    if (fresh) {
        for (std::size_t i = 0; i < eff.size(); ++i)
            eff[i] = static_cast<double>(p.values[i]);
        effPrimed = true;
    }

    // The modulators: their shapes, rates, feels and modes as set, their phase, depth, sustain, speed and
    // swing (and Motion) as the routes moved them last period, each send smoothed so a step (a curve
    // swapped, a modulator switched on, a retrigger) never clicks. A moved speed plays the nearest step
    // (hba::dsp::laneSpeedStep), so a swept speed stays on the grid.
    ModSourceValues src{};
    {
        for (int i = 0; i < kModCount; ++i) {
            auto& cfg = mods[static_cast<std::size_t>(i)];
            // The phase arrives unwrapped (it moves the short way round); Envelope reads it as a start
            // point in the cycle, so it goes back into 0..360 first.
            const ParamId phase = modParam(i, ModField::phase);
            cfg.phaseDeg = displayValue(
                kModDests[static_cast<std::size_t>(kModDestIndex[static_cast<std::size_t>(phase)])], e(phase));
            cfg.depth = e(modParam(i, ModField::depth));
            cfg.sustain = e(modParam(i, ModField::sustain));
            cfg.speed = e(modParam(i, ModField::speed));
            cfg.swing = e(modParam(i, ModField::swing));
        }
        const LaneClock clock{
            uiPpq,   uiNotePpq, uiFreeSec, uiNoteSec, releasedAt >= 0 ? static_cast<double>(releasedAt) * qps : -1.0,
            noteSeed};
        const double motion = e(ParamId::motion);
        for (int i = 0; i < kModCount; ++i) {
            const auto m = static_cast<std::size_t>(i);
            const double send = modSmooth[m].step(evaluateLaneSend(mods, modCurves, i, clock, motion), c);
            src[static_cast<std::size_t>(modulatorSource(i))] = send;
            if (!report)
                continue;
            ui.modValue[m] = static_cast<float>(send);
            const LaneTime time = resolveLaneTime(mods, i);
            ui.modPhase[m] = static_cast<float>(laneTimePhase(time, clock));
            ui.modTime[m] = time;
            switch (time.mode) {
            case ModMode::sync:
                ui.modClock[m] = uiPpq;
                break;
            case ModMode::retrig:
            case ModMode::oneShot:
                ui.modClock[m] = std::max(0.0, uiNotePpq);
                break;
            case ModMode::freeRun:
                ui.modClock[m] = uiFreeSec;
                break;
            case ModMode::freeRetrig:
                ui.modClock[m] = std::max(0.0, uiNoteSec);
                break;
            }
        }
    }
    // Smooth every destination's user/DAW base value first so Pad X and Pad Y can act as matrix sources
    // without feedback loops (even if routed back toward Morph X / Morph Y).
    std::array<double, kModDestCount> baseDest{};
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        double target = destTargets[d];
        if (info.scale == ModScale::wrap && !fresh) {
            const auto& s = spec(info.param);
            const double range = static_cast<double>(s.max) - static_cast<double>(s.min);
            const double current = destSmooth[d].value();
            target = current + range * wrapHalf((target - current) / range);
        }
        baseDest[d] = destSmooth[d].step(target, c);
    }

    const double velCur =
        snap ? (sourceSmooth[velSm].snap(noteVelocity), noteVelocity) : sourceSmooth[velSm].step(noteVelocity, c);
    const int dFEnvVel = kModDestIndex[static_cast<std::size_t>(ParamId::fEnvVel)];
    const double fEnvVelBase =
        dFEnvVel >= 0 ? baseDest[static_cast<std::size_t>(dFEnvVel)] : static_cast<double>(p[ParamId::fEnvVel]);
    const double fEnvVelScale = 1.0 - std::clamp(fEnvVelBase, 0.0, 1.0) * (1.0 - velCur);
    src[static_cast<std::size_t>(ModSource::velocity)] = velCur;
    src[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(glide.current() + static_cast<double>(octaveSt));
    src[static_cast<std::size_t>(ModSource::wheel)] = sourceSmooth[wheelSm].step(wheelTarget, c);
    src[static_cast<std::size_t>(ModSource::pressure)] = sourceSmooth[pressureSm].step(pressureTarget, c);
    src[static_cast<std::size_t>(ModSource::slide)] = sourceSmooth[slideSm].step(slideTarget, c);
    src[static_cast<std::size_t>(ModSource::random)] = sourceSmooth[randomSm].step(noteRandom, c);
    src[static_cast<std::size_t>(ModSource::filterEnv)] = std::clamp(filterEnv.value() * fEnvVelScale, 0.0, 1.0);
    const int dMorphX = kModDestIndex[static_cast<std::size_t>(ParamId::morphX)];
    const int dMorphY = kModDestIndex[static_cast<std::size_t>(ParamId::morphY)];
    src[static_cast<std::size_t>(ModSource::padX)] =
        dMorphX >= 0 ? std::clamp(baseDest[static_cast<std::size_t>(dMorphX)], 0.0, 1.0) : 0.0;
    src[static_cast<std::size_t>(ModSource::padY)] =
        dMorphY >= 0 ? std::clamp(baseDest[static_cast<std::size_t>(dMorphY)], 0.0, 1.0) : 0.0;
    for (int k = 0; k < kMacroCount; ++k)
        src[static_cast<std::size_t>(macroSource(k))] = sourceSmooth[macroSm0 + static_cast<std::size_t>(k)].step(
            std::clamp(static_cast<double>(p[macroParam(k)]), 0.0, 1.0), c);
    for (std::size_t s = 0; s < src.size(); ++s)
        ui.source[s] = static_cast<float>(src[s]);

    // The routes, each source through its route's map, summed per destination.
    const auto sum = modSums(routes, src, ui.route);

    // Every parameter as played: the rest as set, each destination's smoothed base moved by its sum.
    for (std::size_t i = 0; i < eff.size(); ++i) {
        if (kModDestIndex[i] < 0) {
            eff[i] = static_cast<double>(p.values[i]);
            ui.effective[i] = p.values[i];
        }
    }
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        const auto i = static_cast<std::size_t>(info.param);
        const double value = fromModDomain(info, baseDest[d], sum[d]);
        eff[i] = value;
        if (report)
            ui.effective[i] = static_cast<float>(displayValue(info, value));
    }
    glideMs = e(ParamId::glide);
}

// `first`: the first band's harmonic, Sculpt as moved.
void Engine::Impl::updateSculptTargets(const Params& p, double f0, double first, double widthVal, double c,
                                       bool snap) noexcept TF_NONBLOCKING {
    // Stereo Sculpt: Bell / Phaser / Comb / Disperse with subtle stereo A/B detune scaled by Width.
    {
        const auto sMode = static_cast<SculptMode>(
            std::clamp(p.choice(ParamId::sculptMode), 0, static_cast<int>(choices::sculptMode.size()) - 1));
        if (snap) {
            sculptModeCur = sculptModePrev = sMode;
            sculptXfadeMix = 1.0;
        } else if (sMode != sculptModeCur) {
            sculptModePrev = sculptModeCur;
            sculptModeCur = sMode;
            sculptSlot ^= 1;
            sculptA[static_cast<std::size_t>(sculptSlot)].reset();
            sculptB[static_cast<std::size_t>(sculptSlot)].reset();
            sculptXfadeMix = 0.0;
        }

        const int count = std::clamp(p.choice(ParamId::sculptCount), 0, kSculptMaxBands - 1) + 1;
        const double depthEff = e(ParamId::sculptDepth);
        const double gainDb = sculptBellDb(depthEff);
        const double sculptResEff = e(ParamId::sculptRes);
        const double k =
            sMode == SculptMode::disperse ? disperseDamping(sculptResEff, depthEff) : sculptDamping(sculptResEff);
        const double spread = e(ParamId::sculptSpread);
        // Bell tracks exact harmonics; Phaser, Comb and Disperse apply subtle opposing stereo offset when Width > 0.
        const double stereoRatio = sculptStereoRatio(sMode, widthVal);

        sculptCoefsA.setSpecial(count, depthEff, sculptResEff, combDelaySamples(first, f0, stereoRatio, false, fo),
                                snap ? 0 : controlOs);
        sculptCoefsB.setSpecial(count, depthEff, sculptResEff, combDelaySamples(first, f0, stereoRatio, true, fo),
                                snap ? 0 : controlOs);

        for (int i = 0; i < kSculptMaxBands; ++i) {
            const double harmonic = sculptBandHarmonic(sMode, first, spread, depthEff, i);
            const SculptBand a = sculptBand(i, harmonic, count, f0, stereoRatio, false, fo);
            const SculptBand b = sculptBand(i, harmonic, count, f0, stereoRatio, true, fo);
            auto& gs = sculptGainSmooth[static_cast<std::size_t>(i)];
            const double target = a.on ? gainDb : 0.0;
            double db = gs.step(target, c);
            if (std::abs(db - target) < 1e-3) {
                gs.snap(target);
                db = target;
            }
            const double m = sculptBellMix(db, k);
            sculptCoefsA.setTarget(i, a.g, k, m, snap ? 0 : controlOs);
            sculptCoefsB.setTarget(i, b.g, k, m, snap ? 0 : controlOs);
        }
    }
}

void Engine::Impl::controlTick(const Params& p, bool report) noexcept TF_NONBLOCKING {
    const bool snap = snapNext;
    snapNext = false;
    const double c = snap ? 1.0 : tickCoef;
    // Every modulated value, evaluated at the end of this control period.
    modTick(p, c, snap, report);
    const auto step = [&](Sm id, double target) noexcept TF_NONBLOCKING { smooth[id].step(target, c); };
    filterRoutingCur = static_cast<FilterRouting>(
        std::clamp(p.choice(ParamId::filterRouting), 0, static_cast<int>(choices::filterRouting.size()) - 1));
    const auto f2typePreview = static_cast<Filter2Type>(
        std::clamp(p.choice(ParamId::filter2Type), 0, static_cast<int>(choices::filter2Type.size()) - 1));
    const bool f2Active = f2typePreview != Filter2Type::off;
    const bool wantInterFold = f2Active && filterRoutingCur == FilterRouting::interFold;
    step(filterPosSm,
         wantInterFold ? 0.0 : (p.choice(ParamId::filterPos) == static_cast<int>(TractPos::post) ? 1.0 : 0.0));
    step(tractPosSm, p.choice(ParamId::tractPos) == static_cast<int>(TractPos::post) ? 1.0 : 0.0);
    step(interFoldSm, wantInterFold ? 1.0 : 0.0);
    step(parallelSm, (f2Active && filterRoutingCur == FilterRouting::parallel) ? 1.0 : 0.0);
    step(splitSm, (f2Active && filterRoutingCur == FilterRouting::split) ? 1.0 : 0.0);
    step(limitOn, p.on(ParamId::limit) ? 1.0 : 0.0);
    step(bend, bendTarget);
    const std::array<double, 4> envelope{e(ParamId::ampAttack), e(ParamId::ampDecay), e(ParamId::ampSustain),
                                         e(ParamId::ampRelease)};
    if (envelope != envelopeSet) {
        envelopeSet = envelope;
        gate.setEnvelope(envelope[0], envelope[1], envelope[2], envelope[3]);
    }
    const std::array<double, 4> fEnv{e(ParamId::fEnvAttack), e(ParamId::fEnvDecay), e(ParamId::fEnvSustain),
                                     e(ParamId::fEnvRelease)};
    if (fEnv != filterEnvSet) {
        filterEnvSet = fEnv;
        filterEnv.setEnvelope(fEnv[0], fEnv[1], fEnv[2], fEnv[3]);
    }

    // Slow organic analog oscillator drift phases (zero impact when drift == 0).
    const double dtSec = static_cast<double>(controlBase) / fs;
    driftPhaseA += 0.173 * dtSec;
    if (driftPhaseA >= 1.0)
        driftPhaseA -= 1.0;
    driftPhaseB += 0.289 * dtSec;
    if (driftPhaseB >= 1.0)
        driftPhaseB -= 1.0;

    // Pitch + phase-locked Pitch Punch transient (with expressive glide curve).
    glide.advance(controlBase, e(ParamId::glideCurve));
    punch.advance(controlBase, e(ParamId::punchMs));
    double incM, incAv, incBv;
    pitchIncrements(incM, incAv, incBv);
    hz = static_cast<float>(incM * fo);

    // Env 2 (velocity-scaled) directly drives Filter Cutoff and Vocal Tract Y.
    const double env2Val =
        std::clamp(filterEnv.value() * (1.0 - e(ParamId::fEnvVel) * (1.0 - sourceSmooth[velSm].value())), 0.0, 1.0);

    // Oversampled targets.
    std::array<double, osCount> t{};
    t[incMaster] = incM;
    t[incA] = incAv;
    t[incB] = incBv;
    t[incLockA] = incM * e(ParamId::aRatio);
    t[incLockB] = incM * e(ParamId::bRatio);
    // Phase offsets in cycles, not wrapped (the oscillator wraps), so a ramp
    // never sweeps the long way round.
    t[offA] = e(ParamId::aPhase) / 360.0;
    t[offB] = e(ParamId::bPhase) / 360.0;
    const auto coupling = static_cast<float>(e(ParamId::coupling));
    t[pmA] = feel::pmIndex(static_cast<float>(e(ParamId::aPm)), coupling);
    t[pmB] = feel::pmIndex(static_cast<float>(e(ParamId::bPm)), coupling);
    t[fbGain] = feel::feedbackRadians(static_cast<float>(e(ParamId::fbAmount)));

    // Osc balance: 0 = centered Osc A, 0.5 = full stereo A/B, 1 = centered Osc B.
    const double bal = std::clamp(e(ParamId::oscBalance), 0.0, 1.0);
    t[oscGainA] = std::clamp(2.0 * (1.0 - bal), 0.0, 1.0);
    t[oscGainB] = std::clamp(2.0 * bal, 0.0, 1.0);

    // Sub oscillator routing: subFuse = 0 fuses Sub straight into the voice mix (cohesive bass);
    // subFuse = 1 moves Sub onto the dedicated bypass bus + engages the split growl clipper.
    const double subLvl = e(ParamId::subLevel);
    const double fuseAmt = std::clamp(e(ParamId::subFuse), 0.0, 1.0);
    t[subFusedGain] = (1.0 - fuseAmt) * subLvl;
    t[subBypassGain] = fuseAmt * subLvl;
    subDownOct = p.choice(ParamId::subOctave) == static_cast<int>(SubOctave::downOct);

    // Filter A cutoff in Hz + keytrack + Env 2 sweep (+/-4 octaves).
    const double f0 = incM * fo;
    const double keytrack = e(ParamId::filterKeytrack);
    const double cutoffEnvHz =
        std::clamp(e(ParamId::cutoff) * std::exp2(4.0 * e(ParamId::fEnvCutoff) * env2Val), 20.0, 22000.0);
    const double reachHz = filterCutoffHz(cutoffEnvHz, keytrack, f0, fo);
    t[reachHzO] = reachHz;
    t[reachG] = SvfCoefs::prewarp(reachHz, fo);
    t[topG] = SvfCoefs::prewarp(topCutoffHz(cutoffEnvHz, keytrack, f0, fo), fo);
    const double loopHz = std::min(reachHz, std::max(1200.0, kLoopMaxHarmonic * f0));
    t[loopG] = SvfCoefs::prewarp(std::min(loopHz, kMaxFilterRatio * fo), fo);

    // Feedback delay in cycles of the note (two-tap comb at 1x and 2x cycles).
    const auto fbChoice =
        static_cast<std::size_t>(std::clamp(p.choice(ParamId::fbTime), 0, static_cast<int>(kFbCycles.size()) - 1));
    const double cycles = cycleSmooth.step(kFbCycles[fbChoice], snap ? 1.0 : delayTickCoef);
    const double periodOs = std::clamp(cycles / std::max(incM, 1e-9), 2.0, 0.5 * feedback.maxDelay());
    t[fbPeriod] = periodOs;
    t[fbDelay] = periodOs;

    t[width] = e(ParamId::width);
    t[tractAmt] = e(ParamId::tract);
    t[driveGain] = feel::driveGain(static_cast<float>(e(ParamId::drive)));
    t[asymOffset] = 0.5 * e(ParamId::asym);
    t[warpAmt] = e(ParamId::warp);
    t[subWarmth_] = e(ParamId::subWarmth);
    t[shapeA] = e(ParamId::aShape);
    t[shapeB] = e(ParamId::bShape);
    t[filterResO] = e(ParamId::filterRes);
    t[filterDriveG] = filterDriveGain(e(ParamId::filterDrive));
    t[filterPost_] = std::clamp(sm(filterPosSm), 0.0, 1.0);
    t[interFoldO] = std::clamp(sm(interFoldSm), 0.0, 1.0);
    t[parallelO] = std::clamp(sm(parallelSm), 0.0, 1.0);
    t[splitO] = std::clamp(sm(splitSm), 0.0, 1.0);
    t[reeseCrossO] = e(ParamId::reeseCross);
    t[crossFmO] = e(ParamId::crossFm);
    t[filter2HzO] = filterCutoffHz(e(ParamId::filter2Cutoff), keytrack, f0, fo);
    t[filter2ResO] = e(ParamId::filter2Res);
    t[filterMixO] = e(ParamId::filterMix);
    const double splitG = SvfCoefs::prewarp(std::min(splitCrossoverHz(t[filterMixO]), kMaxFilterRatio * fo), fo);
    t[splitGainO] = splitG / (1.0 + splitG);
    t[stage2DriveO] = std::clamp((0.25 + 0.75 * e(ParamId::drive)) * t[filterMixO] * t[interFoldO], 0.0, 1.0);
    // Cytomic 2nd-order Butterworth High-Shelf Air band: A = 10^(9*air/40), gShelf = g * sqrt(A) anchors
    // the half-gain midpoint (|H| = A) cleanly at airCornerHz (2.2..5.2 kHz).
    const double airA = std::pow(10.0, (9.0 * e(ParamId::air)) / 40.0);
    t[airAmtO] = airA;
    const double airCornerHz = std::clamp(32.0 * f0, 2200.0, 5200.0);
    const double aG = SvfCoefs::prewarp(std::min(airCornerHz, kMaxFilterRatio * fo), fo);
    t[airG] = aG * std::sqrt(airA);

    // The stack: equal-power gains for its size, Szabo's offsets scaled by
    // Spread (squared, for a fine low end) and Beat in cents, or under Beat lock
    // by a fraction of one beat per division in Hz.
    {
        const int count = std::clamp(p.choice(ParamId::stack), 0, hba::dsp::kMaxUnison - 1) + 1;
        const auto gains = hba::dsp::unisonGains(count, kStackSideLevel);
        const double spreadAmt = e(ParamId::spread);
        const double beatAmt = e(ParamId::beat);
        const double lockStep = beatLockOn ? beatLockHz(anchorBpmOrCurrent(), beatAmt) / fo : 0.0;
        for (std::size_t j = 0; j < stackMul.size(); ++j) {
            t[stackGain0 + j] = j == 0 ? gains.centre : static_cast<int>(j) < count ? gains.side : 0.0;
            // A side voice past the stack only fades out; its detune need not move.
            if (j > 0 && static_cast<int>(j) >= count && os[stackGain0 + j].value == 0.0)
                continue;
            const double offset = hba::dsp::kSzaboOffsets[j];
            stackMul[j] = beatLockOn ? 1.0 : std::exp2(stackCents(offset, spreadAmt, beatAmt) / 1200.0);
            stackAdd[j] = offset * spreadAmt * lockStep;
        }
    }
    t[tractPost_] = std::clamp(sm(tractPosSm), 0.0, 1.0);

    // Fit: bypass sub runs ahead of its oscillator phase by the LR4 lag at subHz plus Fit; fused sub uses Fit alone.
    const double splitHz = subSplitHz(e(ParamId::subSplit), f0);
    const double fitCyc = e(ParamId::fit) / 360.0;
    const double subHz = subDownOct ? 0.5 * f0 : f0;
    const double rotation = lr4LowpassLagCycles(subHz, splitHz, fs) + fitCyc;
    t[subRot] = snap ? rotation : os[subRot].value + wrapHalf(rotation - os[subRot].value);
    t[subFitRot] = snap ? fitCyc : os[subFitRot].value + wrapHalf(fitCyc - os[subFitRot].value);

    // Vocal Tract: 3 lush zero-hollowing modes (Tube Kelly-Lochbaum, Formant Cascade, Cavity Z-Plane)
    // driven by the 2D X/Y pad + Env 2 + Size + Focus with click-free mode crossfade.
    const double effTractX = std::clamp(e(ParamId::morphX), 0.0, 1.0);
    const double effTractY = std::clamp(e(ParamId::morphY) + e(ParamId::fEnvTract) * env2Val, 0.0, 1.0);
    const double sizeSt = e(ParamId::tractShift);
    const double focus = e(ParamId::tractQ);
    const double unvHz =
        std::clamp((1200.0 + 1800.0 * effTractX + 900.0 * effTractY) * std::exp2(sizeSt / 12.0), 400.0, 9000.0);
    t[unvoicedO] = e(ParamId::unvoiced) * 0.45;
    t[unvG] = SvfCoefs::prewarp(std::min(unvHz, kMaxFilterRatio * fo), fo);

    // Weight: dry -> one one-pole -> two at the pivot, level-matched over
    // the octave above it.
    const auto blend =
        weightBlend(feel::weightSlopeDb(static_cast<float>(e(ParamId::weight))), weightPivotHz(f0, splitHz), fo);
    t[weightG] = blend.gain;
    t[weightDry] = blend.dry;
    t[weightOne] = blend.one;
    t[weightTwo] = blend.two;
    for (std::size_t i = 0; i < osCount; ++i) {
        if (snap)
            os[i].snap(t[i]);
        else
            os[i].to(t[i], controlOs);
    }
    // A side voice that has faded out lands exactly on zero, so it is skipped.
    stackEnd = 1;
    for (std::size_t i = stackGain0 + 1; i <= stackGainLast; ++i) {
        if (t[i] == 0.0 && std::abs(os[i].value) < 1e-9)
            os[i].snap(0.0);
        if (t[i] != 0.0 || os[i].value != 0.0)
            stackEnd = i - stackGain0 + 1;
    }

    updateSculptTargets(p, f0, e(ParamId::sculpt), t[width], c, snap);

    const auto tMode = static_cast<VocalTractMode>(
        std::clamp(p.choice(ParamId::tractMode), 0, static_cast<int>(choices::tractMode.size()) - 1));
    if (snap) {
        tractFrom = tractTo = tMode;
        tractModeXfade = 1.0;
    } else if (tMode != tractTo && tMode == tractFrom) {
        tractFrom = tractTo;
        tractTo = tMode;
        tractModeXfade = 1.0 - tractModeXfade;
    } else if (tMode != tractTo) {
        tractFrom = tractModeXfade >= 0.5 ? tractTo : tractFrom;
        tractTo = tMode;
        tractModeXfade = 0.0;
        for (auto* tr : {&tractPreA, &tractPreB, &tractPostA, &tractPostB})
            tr->resetMode(tMode);
    }
    const bool tractUsed = os[tractAmt].value > 1.0e-5 || t[tractAmt] > 1.0e-5;
    const bool preUsed = tractUsed && (os[tractPost_].value < 1.0 - 1.0e-5 || t[tractPost_] < 1.0 - 1.0e-5);
    const bool postUsed = tractUsed && (os[tractPost_].value > 1.0e-5 || t[tractPost_] > 1.0e-5);
    if (!preUsed)
        tractPreSnap = true;
    if (!postUsed)
        tractPostSnap = true;
    if (preUsed || postUsed) {
        const int vA = std::clamp(p.choice(ParamId::vowelA), 0, 5);
        const int vB = std::clamp(p.choice(ParamId::vowelB), 0, 5);
        const double stereoSt = 0.28 * t[width];
        const bool snapPre = snap || tractPreSnap;
        const bool snapPost = snap || tractPostSnap;
        const int preSteps = snapPre ? 0 : controlOs;
        const int postSteps = snapPost ? 0 : controlOs;
        const auto applyMode = [&](VocalTractMode mode) noexcept TF_NONBLOCKING {
            const auto targetsA =
                VocalTractTargets::compute(mode, effTractX, effTractY, sizeSt + stereoSt, focus, fo, vA, vB);
            const auto targetsB = stereoSt == 0.0 ? targetsA
                                                  : VocalTractTargets::compute(mode, effTractX, effTractY,
                                                                               sizeSt - stereoSt, focus, fo, vA, vB);
            if (preUsed) {
                tractPreA.applyTargets(mode, targetsA, preSteps, snapPre);
                tractPreB.applyTargets(mode, targetsB, preSteps, snapPre);
            }
            if (postUsed) {
                tractPostA.applyTargets(mode, targetsA, postSteps, snapPost);
                tractPostB.applyTargets(mode, targetsB, postSteps, snapPost);
            }
        };
        applyMode(tractTo);
        if (tractFrom != tractTo)
            applyMode(tractFrom);
        if (preUsed)
            tractPreSnap = false;
        if (postUsed)
            tractPostSnap = false;
    }

    // Fold type: crossfade on change.
    const auto type = static_cast<FoldType>(
        std::clamp(p.choice(ParamId::foldType), 0, static_cast<int>(choices::foldType.size()) - 1));
    if (snap) {
        foldFrom = foldTo = type;
        foldMix = 1.0;
    } else if (type != foldTo) {
        foldFrom = foldMix >= 0.5 ? foldTo : foldFrom;
        foldTo = type;
        foldMix = 0.0;
    }

    // Voice models and filter type: crossfade on change.
    const auto updateModel = [&](VoiceStack& v, ParamId id) noexcept TF_NONBLOCKING {
        const auto m =
            static_cast<VoiceModel>(std::clamp(p.choice(id), 0, static_cast<int>(choices::voiceModel.size()) - 1));
        if (snap) {
            v.from = v.to = m;
            v.mix = 1.0;
        } else if (m != v.to) {
            v.from = v.mix >= 0.5 ? v.to : v.from;
            v.to = m;
            v.mix = 0.0;
        }
    };
    updateModel(stackA, ParamId::aModel);
    updateModel(stackB, ParamId::bModel);
    // The non-sine models' constants, once the models are settled (Sine reads
    // its Shape per sample). Smooth control-rate peakInc keeps FS-FM band-limited without per-sample PM aliasing.
    const double xfmPeak = t[crossFmO] > 1.0e-5 ? (4.2 * t[crossFmO] * t[crossFmO]) : 0.0;
    if (stackA.to != VoiceModel::sine || stackA.from != VoiceModel::sine) {
        const double peakIncA = t[incA] + (std::abs(t[pmA]) + t[fbGain] + xfmPeak) * t[incMaster];
        stackA.shape = modelShape(t[shapeA], peakIncA);
    }
    if (stackB.to != VoiceModel::sine || stackB.from != VoiceModel::sine) {
        const double peakIncB = t[incB] + (std::abs(t[pmB]) + t[fbGain] + xfmPeak) * t[incMaster];
        stackB.shape = modelShape(t[shapeB], peakIncB);
    }
    const auto ftype = static_cast<FilterType>(
        std::clamp(p.choice(ParamId::filterType), 0, static_cast<int>(choices::filterType.size()) - 1));
    if (snap) {
        filterFrom = filterTo = ftype;
        filterXfade = 1.0;
    } else if (ftype != filterTo && ftype == filterFrom) {
        // Back to the type still fading out: reverse the fade and swap shared slots so each keeps its state.
        if (isSharedFilter(filterFrom) && isSharedFilter(filterTo)) {
            for (auto* filter : {&filterPreA, &filterPreB, &filterPostA, &filterPostB})
                filter->swapSharedSlots();
        }
        filterFrom = filterTo;
        filterTo = ftype;
        filterXfade = 1.0 - filterXfade;
    } else if (ftype != filterTo) {
        const FilterType prevTo = filterTo;
        const bool advanceFrom = filterXfade >= 0.5;
        filterFrom = advanceFrom ? prevTo : filterFrom;
        filterTo = ftype;
        filterXfade = 0.0;
        // Switching back into a shared filter while a shared filterFrom is live in sharedSlot_ must flip slots.
        const bool flipShared = advanceFrom || !isSharedFilter(prevTo);
        for (auto* filter : {&filterPreA, &filterPreB, &filterPostA, &filterPostB})
            filter->resetType(ftype, flipShared);
    }

    const auto f2type = f2typePreview;
    if (snap) {
        filter2From = filter2To = f2type;
        filter2Xfade = 1.0;
    } else if (f2type != filter2To && f2type == filter2From) {
        for (auto* f2 : {&filter2PreA, &filter2PreB, &filter2PostA, &filter2PostB})
            f2->swapSlots();
        filter2From = filter2To;
        filter2To = f2type;
        filter2Xfade = 1.0 - filter2Xfade;
    } else if (f2type != filter2To) {
        const bool advanceFrom = filter2Xfade >= 0.5;
        filter2From = advanceFrom ? filter2To : filter2From;
        filter2To = f2type;
        filter2Xfade = 0.0;
        for (auto* f2 : {&filter2PreA, &filter2PreB, &filter2PostA, &filter2PostB})
            f2->resetTarget(advanceFrom);
    }

    // Base rate.
    cSub = butterworth(splitHz, fs);
    // Two post-clip BW4 HPs at 1.10x splitHz form an LR8 (-48 dB/oct), at the clipper's 4x rate.
    cSubClip = Bw4Coefs::make(kPostClipSplitRatio * splitHz, fs * ClipTrip::kFactor);
    const double xoverHz = e(ParamId::xover);
    cXover = butterworth(xoverHz, fs);
    cXoverClip = butterworth(xoverHz, fs * ClipTrip::kFactor);
    std::array<double, baseCount> b{};
    b[subLevel] = subLvl;
    b[subFuseAmt] = fuseAmt;
    b[growlLevel] = e(ParamId::growlLevel);
    b[midGain] = dbToGain(e(ParamId::midGain));
    b[sideGain] = dbToGain(e(ParamId::sideGain));
    b[chorusAmt] = e(ParamId::chorus);
    b[chorusRateHz] = e(ParamId::chorusRate);
    b[chorusWidth] = std::clamp(t[width] * 2.0, 0.0, 1.0); // exact 0 (bit-exact mono) at Width = 0%
    b[squashAmt] = e(ParamId::squash);
    b[ceilingGain] = dbToGain(std::min(0.0, e(ParamId::ceiling)));
    b[limitAmt] = std::clamp(sm(limitOn), 0.0, 1.0);
    b[ampVel] = std::clamp(1.0 - e(ParamId::ampVelocity) * (1.0 - sourceSmooth[velSm].value()), 0.0, 1.0);
    // The split-mode growl limiter's static threshold: room for the bypassed sub's steady-state peak.
    const double subPeak = b[subLevel] * b[subFuseAmt] * lr4LowpassMagnitude(subHz, splitHz, fs);
    b[growlCeiling] = staging::growlThreshold(subPeak, b[growlLevel]);
    for (std::size_t i = 0; i < baseCount; ++i) {
        if (snap)
            base[i].snap(b[i]);
        else
            base[i].to(b[i], controlBase);
    }
}

} // namespace tf
