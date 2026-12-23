// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "engine_helpers.h"
#include "sb/engine.h"

#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace sb {

namespace {
using detail::semitoneRatio;

// The parameter each per-sample tone value reads, in Engine::Tone order.
constexpr std::array<ParamId, 16> kToneParams{
    ParamId::bodyHz,      ParamId::pitchDrop, ParamId::pitchCurve,   ParamId::bodyFm,
    ParamId::bodyFmRatio, ParamId::bodyLevel, ParamId::shellTension, ParamId::shellLevel,
    ParamId::wireBuzz,    ParamId::clickAmt,  ParamId::clickTone,    ParamId::wireDuck,
    ParamId::wireTone,    ParamId::wireWidth, ParamId::wireLevel,    ParamId::punch};

constexpr bool tonesReadPerSample() {
    for (const auto id : kToneParams)
        if (kModDestIndex[static_cast<std::size_t>(id)] < 0 ||
            kModDests[static_cast<std::size_t>(kModDestIndex[static_cast<std::size_t>(id)])].timing !=
                ModTiming::sample)
            return false;
    int samples = 0;
    for (const auto& d : kModDests)
        samples += d.timing == ModTiming::sample ? 1 : 0;
    return samples == static_cast<int>(kToneParams.size());
}
static_assert(tonesReadPerSample(), "the engine reads exactly its per-sample destinations every sample");

// Each destination's tone slot, or -1 for one not read every sample.
constexpr std::array<int, kModDestCount> makeToneOfDest() {
    std::array<int, kModDestCount> out{};
    out.fill(-1);
    for (std::size_t t = 0; t < kToneParams.size(); ++t)
        out[static_cast<std::size_t>(kModDestIndex[static_cast<std::size_t>(kToneParams[t])])] = static_cast<int>(t);
    return out;
}
constexpr std::array<int, kModDestCount> kToneOfDest = makeToneOfDest();

constexpr std::size_t destIndex(ParamId id) {
    return static_cast<std::size_t>(kModDestIndex[static_cast<std::size_t>(id)]);
}
constexpr std::size_t src(ModSource s) { return static_cast<std::size_t>(s); }

} // namespace

void Engine::prepare(double sampleRate, int /*maxBlockSize*/, int oversamplingFactor) {
    sampleRate_ = sampleRate > 8000.0 ? sampleRate : 48000.0;
    oversamplingFactor_ =
        (oversamplingFactor == 2 || oversamplingFactor == 4 || oversamplingFactor == 8) ? oversamplingFactor : 4;

    oversamplerL_.prepare(oversamplingFactor_);
    oversamplerR_.prepare(oversamplingFactor_);
    dcL_.prepare(kDcBlockHz, sampleRate_);
    dcR_.prepare(kDcBlockHz, sampleRate_);
    limiter_.prepare(sampleRate_);
    referenceDelay_.prepare(oversamplerL_.latencySamples());
    room_.prepare(sampleRate_);

    // Constants that would otherwise count samples: each keeps its time (or level per hertz) at any rate.
    noiseScale_ = noiseRateScale(sampleRate_);
    wireLowpassL_ = wireLowpassR_ = WireLowpass(sampleRate_);
    tensionInterval_ = std::max(1, static_cast<int>(std::lround(8.0 * sampleRate_ / 48000.0)));
    clickBurstSamples_ = kClickBurstSeconds * sampleRate_;
    settleSamples_ = 64.0 * sampleRate_ / 48000.0;

    lockWindowSamples_ = std::max(64, static_cast<int>(std::lround(0.014 * sampleRate_)));
    mapTables_.build(routes_, kModSources);
    classifyRoutes();
    reset();
}

void Engine::reset() noexcept HBA_NONBLOCKING {
    silence();
    triggerSeq_ = 0;
    ownPpq_ = 0.0;
    ppqNow_ = 0.0;
    freeSamples_ = 0;
    sinceHit_ = 0;
    quartersSinceHit_ = 0.0;
    lfoPlayback_ = {};
    lfoValue_ = 0.0;
    setModWheel(0.0f);
    lfoPhase_ = 0.0;
    telemetry_ = {};
}

void Engine::silence() noexcept HBA_NONBLOCKING {
    for (auto& v : voices_)
        v = {};
    delBodyL_.reset();
    delBodyR_.reset();
    delShellL_.reset();
    delShellR_.reset();
    wireLowpassL_.reset();
    wireLowpassR_.reset();
    delWireL_.reset();
    delWireR_.reset();
    bodyDelSmooth_.reset();
    shellDelSmooth_.reset();
    wireDelSmooth_.reset();
    for (auto& ap : dispL_)
        ap.reset();
    for (auto& ap : dispR_)
        ap.reset();
    for (auto& x : dispActive_)
        x = false;
    scoopRunning_ = roomRunning_ = false;
    dispBudgetSmooth_.reset();
    dispHzSmooth_.reset();
    dispHzNow_ = -1.0;
    scoopBellL_.reset();
    scoopBellR_.reset();
    scoopShelfL_.reset();
    scoopShelfR_.reset();
    room_.reset();
    oversamplerL_.reset();
    oversamplerR_.reset();
    shaperL_.reset();
    shaperR_.reset();
    subSplitL_.reset();
    subSplitR_.reset();
    dcL_.reset();
    dcR_.reset();
    limiter_.reset();
    outGainSmooth_.reset();
    driveSmooth_.reset();
    inputPower_ = scaledPower_ = 0.0;
    driveReference_ = 1.0;
    referenceDelay_.clear();

    measuringLock_ = false;
    lockSample_ = 0;
    lockBandBodySq_ = 0.0;
    lockBandOtherSq_ = 0.0;
    lockBandSumSq_ = 0.0;
    lockLpBody_ = 0.0;
    lockLpOther_ = 0.0;

    telemetry_.modeEnergy = {};
    telemetry_.curvePhase[static_cast<std::size_t>(ModCurve::env1)] = -1.0f;
    telemetry_.curvePhase[static_cast<std::size_t>(ModCurve::env2)] = -1.0f;
    telemetry_.peakL = telemetry_.peakR = telemetry_.gainReductionDb = 0.0f;
    telemetry_.active = false;
}

void Engine::setModWheel(float value) noexcept HBA_NONBLOCKING {
    macroValues_[src(ModSource::wheel)] = std::clamp(value, 0.0f, 1.0f);
}

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING {
    routes_ = routes;
    mapTables_.build(routes_, kModSources);
    classifyRoutes();
}

void Engine::setCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING {
    curves_ = curves;
    lfoCurve_[0] = curves_[static_cast<std::size_t>(ModCurve::lfo)];
}

// The routes read every sample, which tone values they move, and which sources they need.
void Engine::classifyRoutes() noexcept HBA_NONBLOCKING {
    sampleRouteCount_ = 0;
    for (auto& x : toneTouched_)
        x = false;
    sampleUsesEnvelopes_ = false;
    sampleUsesLfo_ = false;
    for (std::size_t r = 0; r < routes_.size(); ++r) {
        const auto& route = routes_[r];
        const auto d = static_cast<std::size_t>(route.dest);
        if (!route.active() || d >= kToneOfDest.size() || kToneOfDest[d] < 0)
            continue;
        sampleRoutes_[static_cast<std::size_t>(sampleRouteCount_++)] = static_cast<std::uint8_t>(r);
        toneTouched_[static_cast<std::size_t>(kToneOfDest[d])] = true;
        sampleUsesEnvelopes_ =
            sampleUsesEnvelopes_ || route.source == ModSource::env1 || route.source == ModSource::env2;
        sampleUsesLfo_ = sampleUsesLfo_ || route.source == ModSource::lfo;
    }
}

double Engine::lfoAt(double hostPpq) noexcept HBA_NONBLOCKING {
    hba::dsp::LaneClock clock;
    clock.hostPpq = hostPpq;
    clock.notePpq = quartersSinceHit_;
    clock.freeSec = static_cast<double>(freeSamples_) / sampleRate_;
    clock.noteSec = static_cast<double>(sinceHit_) / sampleRate_;
    clock.seed = triggerSeq_;
    const double value = lfoPlayback_.play(lfoCfg_, lfoCurve_, 0, clock);
    lfoPhase_ = hba::dsp::resolveLanePhase(lfoCfg_, 0, clock);
    return value;
}

void Engine::voiceSources(const Voice& v, ModSourceValues& s, bool envelopes) const noexcept HBA_NONBLOCKING {
    s[src(ModSource::velocity)] = v.velocity;
    s[src(ModSource::note)] = v.noteSource;
    s[src(ModSource::random)] = v.randomSource;
    if (envelopes) {
        const double age = v.ageSamples / sampleRate_;
        s[src(ModSource::env1)] = envelopeValue(curves_[0], envelopePhase(age, v.env1Ms));
        s[src(ModSource::env2)] = envelopeValue(curves_[1], envelopePhase(age, v.env2Ms));
    }
}

const Engine::Voice* Engine::newestVoice() const noexcept HBA_NONBLOCKING {
    const Voice* best = nullptr;
    for (const auto& v : voices_) {
        if (!v.active)
            continue;
        if (best == nullptr || v.triggerId > best->triggerId)
            best = &v;
    }
    return best;
}

// What a voice reads every sample, from its tone values (the parameters, their routes applied), the Metal its
// hit took and the layer mutes.
Engine::VoiceTone Engine::toneOf(const ToneValues& t, double metal, LayerGates gates) const noexcept HBA_NONBLOCKING {
    const auto at = [&t](Tone tone) { return t[static_cast<std::size_t>(tone)]; };
    const double punch = at(Tone::punch);
    VoiceTone out;
    out.bodyHz = std::clamp(at(Tone::bodyHz), 32.0, 360.0);
    out.pitchDropSt = perf::pitchDropSt(at(Tone::pitchDrop), punch);
    out.dropShapeExp = perf::dropShapeExponent(perf::pitchCurve(at(Tone::pitchCurve), punch));
    out.bodyFm = perf::bodyFm(at(Tone::bodyFm), punch, metal);
    out.bodyFmRatio = std::clamp(at(Tone::bodyFmRatio), 1.0, 7.0);
    out.bodyLevel = gates.body ? perf::bodyLevel(at(Tone::bodyLevel), punch, metal) : 0.0;
    out.shellTension = perf::shellTension(at(Tone::shellTension), punch, metal);
    out.shellLevel = gates.shell ? perf::shellLevel(at(Tone::shellLevel), metal) : 0.0;
    out.wireBuzz = std::clamp(at(Tone::wireBuzz), 0.0, 1.0);
    out.clickAmt = gates.wire ? perf::clickAmount(at(Tone::clickAmt), punch) : 0.0;
    out.clickToneHz = std::clamp(at(Tone::clickTone), 800.0, 12000.0);
    out.wireDuck = perf::wireDuck(at(Tone::wireDuck), punch);
    out.wireToneHz = std::clamp(at(Tone::wireTone), 600.0, 14000.0);
    out.wireWidth = std::clamp(at(Tone::wireWidth), 0.0, 1.0);
    out.wireLevel = gates.wire ? std::clamp(at(Tone::wireLevel), 0.0, 1.0) : 0.0;
    return out;
}

void Engine::setToneFilters(Voice& v, bool click, bool wire) const noexcept HBA_NONBLOCKING {
    if (click)
        v.clickCoefs = clickCoefs(v.tone.clickToneHz, sampleRate_);
    if (wire) {
        v.wireBpCoefs = wireBandCoefs(blockWireColor_, v.tone.wireToneHz, sampleRate_);
        v.wireHpCoefs = wireHighpassCoefs(v.tone.wireToneHz, sampleRate_);
        v.crushInc = crushIncrement(v.tone.wireToneHz, sampleRate_);
    }
}

// One sample's tone for a voice whose per-sample destinations routes move: its sources now, through each
// route's map table.
void Engine::sampleTone(Voice& v, LayerGates gates) noexcept HBA_NONBLOCKING {
    ModSourceValues s = macroValues_;
    s[src(ModSource::lfo)] = lfoValue_;
    voiceSources(v, s, sampleUsesEnvelopes_);
    ToneValues sum{};
    for (int k = 0; k < sampleRouteCount_; ++k) {
        const auto slot = static_cast<std::size_t>(sampleRoutes_[static_cast<std::size_t>(k)]);
        const auto& route = routes_[slot];
        sum[static_cast<std::size_t>(kToneOfDest[static_cast<std::size_t>(route.dest)])] +=
            hba::core::routeSendTable(route, mapTables_[slot], s[src(route.source)]);
    }
    ToneValues t = toneBase_;
    for (std::size_t k = 0; k < t.size(); ++k) {
        if (!toneTouched_[k])
            continue;
        const auto d = destIndex(kToneParams[k]);
        t[k] = hba::core::applyModulation(kModDests[d], toneBase_[k], sum[k]);
        v.played[d] = static_cast<float>(t[k]);
    }
    const double clickHz = v.tone.clickToneHz, wireHz = v.tone.wireToneHz;
    v.tone = toneOf(t, v.hitMetal, gates);
    // New coefficients only when a route moved the frequency since the last sample (not for a velocity route,
    // say, which holds it for the whole hit).
    setToneFilters(v, toneTouched_[static_cast<std::size_t>(Tone::clickTone)] && v.tone.clickToneHz != clickHz,
                   toneTouched_[static_cast<std::size_t>(Tone::wireTone)] && v.tone.wireToneHz != wireHz);
}

void Engine::updateDisperserTargets(double dispHz) noexcept HBA_NONBLOCKING {
    for (int p = 0; p < kDisperserPairs; ++p)
        dispTargetC_[static_cast<std::size_t>(p)] =
            disperserTargetCoef(disperserCornerHz(p, dispHz, sampleRate_), sampleRate_);
    dispHzNow_ = dispHz;
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    return limiter_.latency() + oversamplerL_.latencySamples();
}

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) noexcept {
    // Body, shell modes and wire all decay exponentially (a shell mode's time constant is the fundamental's divided
    // by a factor >= 1, and Humanize stretches any of them by up to 14%), each at most as long as its routes can
    // make it. The hit is 60 dB below its peak once the longest has fallen 80 dB (ln 1e4 time constants): Drive's
    // small-signal gain of up to x8.5 lifts a quiet tail ~18 dB relative to the clipped peak. The room (loops
    // <= 32 ms at feedback <= 0.72) then falls 60 dB within 0.7 s.
    const auto reach = [&](ParamId id, bool longest) {
        const auto d = destIndex(id);
        const auto [lo, hi] = hba::core::modSumBounds(routes, static_cast<ModDest>(d), kModSources);
        return hba::core::applyModulation(kModDests[d], static_cast<double>(params[id]), longest ? hi : lo);
    };
    const double hum = std::clamp(reach(ParamId::humanize, true), 0.0, 1.0);
    const double tight = reach(ParamId::tight, false);
    const double metal = reach(ParamId::metal, true);
    const double shellSec = perf::shellTauSeconds(reach(ParamId::shellDecay, true), tight, metal);
    const double bodySec = perf::bodyTauSeconds(reach(ParamId::bodyDecay, true), tight);
    const double wireSec = perf::wireTauSeconds(reach(ParamId::wireDecay, true), tight);
    const double longestSec = std::max({shellSec, bodySec, wireSec, 0.018}) * (1.0 + 0.14 * hum);
    constexpr double kRoomTailSec = 0.7;
    const ClapExciter clap{params.choice(ParamId::clapHands), reach(ParamId::clapGap, true),
                           reach(ParamId::clapTexture, true)};
    return std::log(1.0e4) * longestSec + kRoomTailSec + 0.001 * clap.tailMs();
}

void Engine::process(const Params& params, float* outL, float* outR, int numSamples) noexcept HBA_NONBLOCKING {
    Transport own;
    own.ppq = ownPpq_;
    process(params, own, outL, outR, numSamples);
    if (numSamples > 0)
        ownPpq_ += static_cast<double>(numSamples) * own.bpm / 60.0 / sampleRate_;
}

void Engine::process(const Params& params, const Transport& transport, float* outL, float* outR,
                     int numSamples) noexcept HBA_NONBLOCKING {
    hba::dsp::ScopedFlushDenormals flushDenormals;
    cachedParams_ = params;
    transport_ = transport;
    ppqNow_ = transport.ppq;
    lfoCfg_[0] = lfoConfig(params);
    for (int k = 0; k < kMacroCount; ++k)
        macroValues_[src(macroSource(k))] = std::clamp(static_cast<double>(params.real(macroParam(k))), 0.0, 1.0);

    if (numSamples <= 0 || outL == nullptr || outR == nullptr)
        return;

    const double sr = sampleRate_;
    const double invSr = 1.0 / sr;
    const double qps = std::max(1.0, transport_.bpm) / 60.0 / sr;
    lfoValue_ = lfoAt(transport_.ppq);
    const bool wasBypassed = std::exchange(bypassed_, params.flag(ParamId::bypass));
    if (bypassed_) {
        if (!wasBypassed)
            silence();
        for (int i = 0; i < numSamples; ++i) {
            outL[i] = 0.0f;
            outR[i] = 0.0f;
        }
        freeSamples_ += numSamples;
        sinceHit_ += numSamples;
        quartersSinceHit_ += static_cast<double>(numSamples) * qps;
        publishSinceHit();
        ppqNow_ = transport_.ppq + static_cast<double>(numSamples) * qps;
        return;
    }

    // Layer Mute / Solo resolution
    const auto solo = static_cast<LayerSolo>(std::clamp(params.choice(ParamId::layerSolo), 0, 3));
    LayerGates gates;
    gates.body = (solo == LayerSolo::none) ? !params.flag(ParamId::bodyMute) : (solo == LayerSolo::body);
    gates.shell = (solo == LayerSolo::none) ? !params.flag(ParamId::shellMute) : (solo == LayerSolo::shell);
    gates.wire = (solo == LayerSolo::none) ? !params.flag(ParamId::wireMute) : (solo == LayerSolo::wire);

    const auto bodyWave = static_cast<BodyWave>(std::clamp(params.choice(ParamId::bodyWave), 0, 3));
    blockWireColor_ = static_cast<WireColor>(std::clamp(params.choice(ParamId::wireColor), 0, 2));
    const WireColor wireColor = blockWireColor_;
    const double shellPol = params.flag(ParamId::shellInvert) ? -1.0 : 1.0;
    const double wirePol = params.flag(ParamId::wireInvert) ? -1.0 : 1.0;
    for (std::size_t k = 0; k < kToneParams.size(); ++k)
        toneBase_[k] = static_cast<double>(params[kToneParams[k]]);

    // The destinations read once per block, shared by every voice: their routes follow the newest voice.
    const Voice* newest = newestVoice();
    ModSourceValues blockSources = macroValues_;
    blockSources[src(ModSource::lfo)] = lfoValue_;
    if (newest != nullptr) {
        voiceSources(*newest, blockSources, true);
    } else {
        blockSources[src(ModSource::env1)] = envelopeValue(curves_[0], 1.0);
        blockSources[src(ModSource::env2)] = envelopeValue(curves_[1], 1.0);
    }
    const auto blockSums = modSums(routes_, blockSources);
    std::array<double, kModDestCount> blockPlayed{};
    for (std::size_t d = 0; d < kModDests.size(); ++d)
        blockPlayed[d] =
            hba::core::applyModulation(kModDests[d], static_cast<double>(params[kModDests[d].param]), blockSums[d]);
    const auto block = [&blockPlayed](ParamId id) { return blockPlayed[destIndex(id)]; };
    Performance perfNow;
    perfNow.punch = block(ParamId::punch);
    perfNow.tight = newest != nullptr ? newest->hitTight : block(ParamId::tight);
    perfNow.metal = newest != nullptr ? newest->hitMetal : block(ParamId::metal);
    perfNow.smack = block(ParamId::smack);

    // Micro-offset alignment (+/- 5 ms, smoothed so automation never clicks)
    const double shellOffMs = std::clamp(block(ParamId::shellOffsetMs), -5.0, 5.0);
    const double wireOffMs = std::clamp(block(ParamId::wireOffsetMs), -5.0, 5.0);
    const double minOffMs = std::min(0.0, std::min(shellOffMs, wireOffMs));
    const double targetBodyDel = (0.0 - minOffMs) * 0.001 * sr;
    const double targetShellDel = (shellOffMs - minOffMs) * 0.001 * sr;
    const double targetWireDel = (wireOffMs - minOffMs) * 0.001 * sr;

    // Disperser
    const double dispAmt = perf::disperserAmount(block(ParamId::disperserAmt), perfNow.smack);
    const double dispHz = std::clamp(block(ParamId::disperserHz), 70.0, 2400.0);
    const double targetDispBudget = disperserBudget(dispAmt);

    // Scoop
    const double scoop = perf::scoopAmount(block(ParamId::scoopAmt), perfNow.punch, perfNow.smack);
    const bool useScoop = scoopActive(scoop);
    // The scoop and the room, like a disperser pair, come back in empty rather than with the hit they last held.
    if (useScoop && !scoopRunning_) {
        scoopBellL_.reset();
        scoopBellR_.reset();
        scoopShelfL_.reset();
        scoopShelfR_.reset();
    }
    scoopRunning_ = useScoop;
    if (useScoop) {
        scoopBellL_.coefs = scoopBellCoefs(scoop, sr);
        scoopBellR_.coefs = scoopBellL_.coefs;
        scoopShelfL_.coefs = scoopShelfCoefs(scoop, sr);
        scoopShelfR_.coefs = scoopShelfL_.coefs;
    }

    // Room
    const double roomAmt = std::clamp(block(ParamId::roomAmt), 0.0, 1.0);
    const double roomFb = perf::roomFeedback(roomAmt, perfNow.tight);
    const bool useRoom = roomAmt > 0.003;
    if (useRoom && !roomRunning_)
        room_.reset();
    roomRunning_ = useRoom;

    // Drive (ADAA2, oversampled), mono below the split, limiter
    const double targetDrive = perf::driveAmount(block(ParamId::drive), perfNow.punch, perfNow.smack);
    const auto shaperModel = shaperModelFor(params.choice(ParamId::driveModel));
    const bool subMono = params.flag(ParamId::subMono);
    const bool useLimiter = params.flag(ParamId::limiter);
    const double targetOutGain = hba::dsp::dbToGain(block(ParamId::outputDb));

    // Block-rate filters & constants (no per-sample exp() in the inner loop)
    const auto malletLpCoefs = hba::dsp::SvfCoefs::make(2400.0, 0.75, sr);
    const auto subCoefs = hba::dsp::butterworth(kMonoBelowHz, sr);
    const double clickDecayCoef = std::exp(-1.0 / (kClickTauSeconds * sr));
    const double stealFadeCoef = std::exp(-1.0 / (0.0022 * sr));
    const double bodyAttackSamples = sb::bodyAttackSamples(sr);
    const double smoothLevel = hba::dsp::onePoleCoef(0.0005, invSr);
    const double smoothFast = hba::dsp::onePoleCoef(0.005, invSr);
    const double smoothDisperser = hba::dsp::onePoleCoef(0.020, invSr);
    const double shellTensionDecay = std::exp(-1.0 / (kTensionSeconds * sr));
    const double lockLpAlpha = 1.0 - std::exp(-hba::dsp::kTwoPi * 700.0 * invSr);

    // Each voice's tone for this block, as set (routes that move it per sample override it below)
    constexpr int kVoiceSlots = kMaxVoices + kReleaseVoices;
    for (auto& v : voices_) {
        if (!v.active)
            continue;
        v.tone = toneOf(toneBase_, v.hitMetal, gates);
        setToneFilters(v, true, true);
        for (std::size_t k = 0; k < kToneParams.size(); ++k)
            if (!toneTouched_[k])
                v.played[destIndex(kToneParams[k])] = static_cast<float>(toneBase_[k]);
    }

    float blockPeakL = 0.0f;
    float blockPeakR = 0.0f;
    bool anyVoiceActive = false;

    for (int i = 0; i < numSamples; ++i) {
        if (sampleUsesLfo_)
            lfoValue_ = lfoAt(transport_.ppq + static_cast<double>(i) * qps);
        double rawBodyL = 0.0, rawBodyR = 0.0;
        double rawShellL = 0.0, rawShellR = 0.0;
        double rawWireL = 0.0, rawWireR = 0.0;
        double power = 0.0, scaled = 0.0;

        for (int vi = 0; vi < kVoiceSlots; ++vi) {
            auto& v = voices_[static_cast<std::size_t>(vi)];
            if (!v.active)
                continue;
            anyVoiceActive = true;

            const ArtProfile prof = profileFor(v.art);
            const double velGain = forceGain(v.force);
            const double ms = v.ageSamples * (1000.0 * invSr);

            if (v.releaseStep > 0.0) {
                v.fadeOutGain -= v.releaseStep;
                if (v.fadeOutGain <= 0.0) {
                    v.active = false;
                    continue;
                }
            } else if (v.stealing) {
                v.fadeOutGain *= stealFadeCoef;
                if (v.fadeOutGain < 1e-4) {
                    v.active = false;
                    continue;
                }
            }
            if (v.bodyStealing) {
                v.bodyFadeGain *= stealFadeCoef;
                if (v.bodyFadeGain < 1e-4)
                    v.bodyFadeGain = 0.0;
            }
            if (sampleRouteCount_ > 0)
                sampleTone(v, gates);
            const VoiceTone& tone = v.tone;

            // Layer 1: Fundamental Body
            double bodySample = 0.0, bodyOut = 0.0;
            if (v.bodyEnv > 1e-5 && v.bodyFadeGain > 1e-4 && tone.bodyLevel > 1e-4) {
                const double shapedPitchEnv = dropShape(v.dropU, tone.dropShapeExp);
                const double instBodyHz =
                    tone.bodyHz * v.pitchRatio * v.humPitchMult * semitoneRatio(tone.pitchDropSt * shapedPitchEnv);
                v.bodyPhase = hba::dsp::frac(v.bodyPhase + std::min(instBodyHz, 0.44 * sr) * invSr);
                v.fmPhase = hba::dsp::frac(v.fmPhase + std::min(instBodyHz * tone.bodyFmRatio, 0.44 * sr) * invSr);

                const double fmIdx = tone.bodyFm * 2.8 * (0.15 + 0.85 * shapedPitchEnv) * v.bodyEnv;
                const double attackRamp =
                    (v.ageSamples < bodyAttackSamples)
                        ? (0.5 - 0.5 * std::cos(hba::dsp::kPi * (v.ageSamples + 1.0) / bodyAttackSamples))
                        : 1.0;
                const double theta = hba::dsp::kTwoPi * v.bodyPhase + fmIdx * std::sin(hba::dsp::kTwoPi * v.fmPhase);
                bodySample = bodyShape(bodyWave, theta) * v.bodyEnv * attackRamp;
                bodyOut = bodySample * tone.bodyLevel * prof.bodyGain * velGain * v.fadeOutGain * v.bodyFadeGain;
                rawBodyL += bodyOut * v.dynamicsGain;
                rawBodyR += bodyOut * v.dynamicsGain;
            }
            v.bodyEnv *= v.bodyDecayCoef;
            v.dropU += v.dropStep;

            // Layer 2: Modal Shell and mallet
            double mallet = 0.0;
            switch (v.malletType) {
            case MalletType::woodStick: {
                const double len = std::max(6.0, 0.00038 * sr);
                if (v.ageSamples < len) {
                    const double u = v.ageSamples / len;
                    mallet = std::sin(hba::dsp::kTwoPi * u) * std::sin(hba::dsp::kPi * u) * (2.6 / len);
                }
                break;
            }
            case MalletType::hardFelt: {
                const double len = std::max(14.0, 0.00145 * sr);
                if (v.ageSamples < len) {
                    const double u = v.ageSamples / len;
                    const double env = std::sin(hba::dsp::kPi * u);
                    mallet = std::sin(hba::dsp::kTwoPi * u) * env * env * (3.1 / len);
                }
                break;
            }
            case MalletType::metalHammer: {
                const double len = std::max(4.0, 0.00018 * sr);
                if (v.ageSamples < len) {
                    const double u = v.ageSamples / len;
                    mallet = (std::sin(hba::dsp::kTwoPi * u) + 0.55 * std::sin(4.0 * hba::dsp::kPi * u)) *
                             std::sin(hba::dsp::kPi * u) * (2.4 / len);
                }
                break;
            }
            case MalletType::rimFlam: {
                const double len = std::max(5.0, 0.00030 * sr);
                const double flamGap = 0.0022 * sr;
                if (v.ageSamples < len) {
                    const double u = v.ageSamples / len;
                    mallet = std::sin(hba::dsp::kTwoPi * u) * std::sin(hba::dsp::kPi * u) * (2.0 / len);
                } else if (v.ageSamples >= flamGap && v.ageSamples < flamGap + len) {
                    const double u = (v.ageSamples - flamGap) / len;
                    mallet = -std::sin(hba::dsp::kTwoPi * u) * std::sin(hba::dsp::kPi * u) * (1.75 / len);
                }
                break;
            }
            case MalletType::skinThump: {
                // Noise whose level per hertz is fixed and whose area is the pulse's: the same excitation at any
                // rate (5.2 / sqrt(len) does both, len counting the pulse's samples).
                const double len = std::max(16.0, 0.0018 * sr);
                if (v.ageSamples < len) {
                    const double u = v.ageSamples / len;
                    const double rawN = nextNoise(v.rngL) * std::sin(hba::dsp::kPi * u);
                    double mv1 = 0.0, mv2 = 0.0;
                    v.malletLp.tick(malletLpCoefs, rawN, mv1, mv2);
                    mallet = mv2 * (5.2 / std::sqrt(len));
                }
                break;
            }
            case MalletType::laserSnap: {
                const double len = std::max(10.0, 0.00095 * sr);
                if (v.ageSamples < len) {
                    const double u = v.ageSamples / len;
                    const double chirpHz = 3600.0 * std::pow(0.09, u);
                    v.malletChirpPhase += hba::dsp::kTwoPi * std::min(chirpHz, 0.42 * sr) * invSr;
                    mallet = std::sin(v.malletChirpPhase) * std::sin(hba::dsp::kPi * u) * (3.0 / len);
                }
                break;
            }
            }

            // Skip tension trig updates once shellEnergy decays below 1e-4 (and update every 1/6 ms).
            const bool updateTension = ((static_cast<int>(v.ageSamples) % tensionInterval_) == 0) &&
                                       (tone.shellTension > 0.005) && (v.shellEnergy > 1e-4);
            const double tensionScale = tone.shellTension * kTensionBend * v.shellEnergy * v.force;

            double sL = 0.0;
            double sR = 0.0;
            double modePower = 0.0;
            const double shellDriveScale = tone.shellLevel * prof.shellGain * velGain * v.fadeOutGain * 0.48;

            for (int k = 0; k < kModeCount; ++k) {
                auto& m = v.modes[static_cast<std::size_t>(k)];
                if (m.excWeight <= 1e-6)
                    continue;

                if (updateTension) {
                    const double modHz = std::min(
                        0.44 * sr, m.baseFreqHz * (1.0 + tensionScale * (1.0 + 0.03 * static_cast<double>(k))));
                    const double w = hba::dsp::kTwoPi * modHz * invSr;
                    m.cosW = std::cos(w);
                    m.sinW = std::sin(w);
                }

                const double nextRe = (m.re * m.cosW - m.im * m.sinW) * m.decayCoef + mallet * m.excWeight;
                const double nextIm = (m.re * m.sinW + m.im * m.cosW) * m.decayCoef;
                m.re = nextRe;
                m.im = nextIm;

                sL += nextRe * m.gainL;
                sR += nextRe * m.gainR;
                modePower += nextRe * nextRe + nextIm * nextIm;
            }
            v.shellEnergy *= shellTensionDecay;
            // Narrow only the side signal, leaving the shell's mono sum and the buzz coupling intact.
            const double narrow = (1.0 - v.width.at(ms, 1.0)) * 0.5 * (sL - sR);
            const double shellOutL = (sL - narrow) * shellDriveScale * shellPol;
            const double shellOutR = (sR + narrow) * shellDriveScale * shellPol;
            rawShellL += shellOutL * v.dynamicsGain;
            rawShellR += shellOutR * v.dynamicsGain;

            // Layer 3: Click and Wire
            // White noise at a fixed level per hertz (noiseScale_ is 1 at 48 kHz).
            const double rawL = nextNoise(v.rngL);
            const double rawR = nextNoise(v.rngR);
            const double nL = rawL * noiseScale_;
            const double nR = rawR * noiseScale_;

            double clickSig = 0.0;
            if (v.clickEnv > 1e-5) {
                if (tone.clickAmt > 0.005) {
                    const double burst = (v.ageSamples < clickBurstSamples_ ? 1.0 : nL * kClickNoiseGain) * v.clickEnv;
                    clickSig =
                        clickFilterTick(v.clickBp, v.clickCoefs, burst) * tone.clickAmt * prof.clickGain * kClickGain;
                }
                v.clickEnv *= clickDecayCoef;
            }

            double wireL = 0.0, wireR = 0.0;
            if (v.wireEnv > 1e-5) {
                if (tone.wireLevel > 0.005) {
                    double srcL = nL;
                    double independent = nR;

                    if (wireColor == WireColor::crushedMetal) {
                        // A sample-and-hold steps at a fixed rate in Hz: it holds the noise's own level.
                        v.crushPhase += v.crushInc;
                        if (v.crushPhase >= 1.0) {
                            v.crushPhase -= 1.0;
                            v.crushHoldL = rawL;
                            v.crushHoldR = rawR;
                        }
                        srcL = v.crushHoldL;
                        independent = v.crushHoldR;
                    }

                    // Keep the shared/independent ratio but sum their powers, so Width never pans the wire.
                    const double w = v.width.at(ms, tone.wireWidth);
                    const double shared = 1.0 - w;
                    const double srcR = (shared * srcL + w * independent) / std::sqrt(shared * shared + w * w);

                    const double texL =
                        wireFilterTick(wireColor, v.wireBpL, v.wireHpL, v.wireBpCoefs, v.wireHpCoefs, srcL);
                    const double texR =
                        wireFilterTick(wireColor, v.wireBpR, v.wireHpR, v.wireBpCoefs, v.wireHpCoefs, srcR);

                    // Sympathetic snare-wire rattle coupled to the vibrating head and body
                    const double headDrive = wireHeadDrive(sL + sR, bodySample);
                    const double buzzMod = wireBuzzGain(tone.wireBuzz, headDrive);

                    const double duckGain = 1.0 - tone.wireDuck * v.duckEnv;
                    const double envW =
                        v.clap.gain(ms) * v.wireEnv * duckGain * buzzMod * tone.wireLevel * prof.wireGain * kWireGain;
                    wireL = texL * envW;
                    wireR = texR * envW;
                }
                if (ms >= v.clap.tailMs())
                    v.wireEnv *= v.wireDecayCoef;
                v.duckEnv *= v.duckDecayCoef;
            }

            const double wireOutL = (clickSig + wireL) * velGain * v.fadeOutGain * wirePol;
            const double wireOutR = (clickSig + wireR) * velGain * v.fadeOutGain * wirePol;
            rawWireL += wireOutL * v.dynamicsGain;
            rawWireR += wireOutR * v.dynamicsGain;

            const double energy = 2.0 * bodyOut * bodyOut + shellOutL * shellOutL + shellOutR * shellOutR +
                                  wireOutL * wireOutL + wireOutR * wireOutR;
            power += energy;
            scaled += energy * v.dynamicsGain * v.dynamicsGain;

            v.ageSamples += 1.0;

            if (v.ageSamples > settleSamples_ && v.bodyEnv < 1.5e-5 && v.wireEnv < 1.5e-5 && v.clickEnv < 1.5e-5 &&
                modePower < 1e-10) {
                v.active = false;
            }
        }
        ++freeSamples_;
        ++sinceHit_;
        quartersSinceHit_ += qps;

        // Smoothed fractional micro-delays (no zipper under automation)
        const double bDel = bodyDelSmooth_.step(targetBodyDel, smoothFast);
        const double sDel = shellDelSmooth_.step(targetShellDel, smoothFast);
        const double wDel = wireDelSmooth_.step(targetWireDel, smoothFast);

        delBodyL_.push(rawBodyL);
        delBodyR_.push(rawBodyR);
        delShellL_.push(rawShellL);
        delShellR_.push(rawShellR);
        delWireL_.push(wireLowpassL_.process(rawWireL));
        delWireR_.push(wireLowpassR_.process(rawWireR));

        const double alignedBodyL = delBodyL_.readFrac(bDel);
        const double alignedBodyR = delBodyR_.readFrac(bDel);
        const double alignedShellL = delShellL_.readFrac(sDel);
        const double alignedShellR = delShellR_.readFrac(sDel);
        const double alignedWireL = delWireL_.readFrac(wDel);
        const double alignedWireR = delWireR_.readFrac(wDel);

        // The lock meter: how the aligned layers sum below 700 Hz over the hit's first 14 ms.
        if (measuringLock_) {
            const double bM = 0.5 * (alignedBodyL + alignedBodyR);
            const double sM = 0.5 * (alignedShellL + alignedShellR);
            const double wM = 0.5 * (alignedWireL + alignedWireR);
            lockLpBody_ += lockLpAlpha * (bM - lockLpBody_);
            lockLpOther_ += lockLpAlpha * ((sM + wM) - lockLpOther_);
            lockBandBodySq_ += lockLpBody_ * lockLpBody_;
            lockBandOtherSq_ += lockLpOther_ * lockLpOther_;
            lockBandSumSq_ += (lockLpBody_ + lockLpOther_) * (lockLpBody_ + lockLpOther_);
            if (++lockSample_ >= lockWindowSamples_) {
                measuringLock_ = false;
                // 0% = total destructive cancellation, 50% = orthogonal/uncorrelated, 100% = full constructive lock
                if (lockBandBodySq_ > 1e-8 && lockBandOtherSq_ > 1e-8) {
                    const double cross = 0.5 * (lockBandSumSq_ - lockBandBodySq_ - lockBandOtherSq_);
                    const double r = std::clamp(cross / std::sqrt(lockBandBodySq_ * lockBandOtherSq_), -1.0, 1.0);
                    telemetry_.phaseLockPct = static_cast<float>(std::clamp(50.0 + 50.0 * r, 0.0, 100.0));
                } else {
                    telemetry_.phaseLockPct = 100.0f;
                }
            }
        }

        double sumL = alignedBodyL + alignedShellL + alignedWireL;
        double sumR = alignedBodyR + alignedShellR + alignedWireR;

        // Disperser: amount and corner glide (20 ms) so automating Disperser or Smack moves pairs in and out
        // without a step.
        double dispBudgetNow = dispBudgetSmooth_.step(targetDispBudget, smoothDisperser);
        if (std::abs(dispBudgetNow - targetDispBudget) < 1.0e-4) {
            dispBudgetSmooth_.snap(targetDispBudget);
            dispBudgetNow = targetDispBudget;
        }
        double dispHzNow = dispHzSmooth_.step(dispHz, smoothDisperser);
        if (std::abs(dispHzNow - dispHz) < 1.0e-4 * dispHz) {
            dispHzSmooth_.snap(dispHz);
            dispHzNow = dispHz;
        }
        if (dispHzNow != dispHzNow_ && ((i & 3) == 0 || dispHzNow == dispHz))
            updateDisperserTargets(dispHzNow);
        for (int p = 0; p < kDisperserPairs; ++p) {
            const auto pi = static_cast<std::size_t>(p);
            bool inPlay = false;
            const double c = disperserPairCoef(p, dispBudgetNow, dispTargetC_[pi], inPlay);
            if (!inPlay) {
                dispActive_[pi] = false;
                continue;
            }
            // A pair joining the chain starts from the identity's (zero) state, not whatever it held when it left.
            if (!dispActive_[pi]) {
                dispL_[pi].reset();
                dispR_[pi].reset();
                dispActive_[pi] = true;
            }
            dispL_[pi].c = c;
            dispR_[pi].c = c;
            sumL = dispL_[pi].process(sumL);
            sumR = dispR_[pi].process(sumR);
        }

        // Scoop, before the drive
        if (useScoop) {
            sumL = scoopShelfL_.process(scoopBellL_.process(sumL));
            sumR = scoopShelfR_.process(scoopBellR_.process(sumR));
        }

        // Room: early reflections gluing Body, Shell and Wire into one space
        if (useRoom)
            room_.process(sumL, sumR, roomAmt, roomFb, sumL, sumR);

        // Factor the common velocity gain out of the shared shaper. A lone hit keeps its
        // drive colour exactly. On overlaps the RMS ratio weights each voice by its audible
        // contribution, so a soft retrigger cannot turn down the whole ringing drum.
        const bool isolated = inputPower_ <= 1.0e-20;
        inputPower_ += smoothFast * (power - inputPower_);
        scaledPower_ += smoothFast * (scaled - scaledPower_);
        if (inputPower_ > 1.0e-20) {
            const double reference = std::sqrt(scaledPower_ / inputPower_);
            driveReference_ = isolated ? reference : driveReference_ + smoothLevel * (reference - driveReference_);
        }

        // Drive: oversampled ADAA2 shaper
        const double curDrive = driveSmooth_.step(targetDrive, smoothFast);
        {
            const int osN = oversamplerL_.factor();
            // Compensate the wet path alone. The dry path and its filter history stay in the actual mix.
            const double gain = driveGain(curDrive) / driveReference_;
            const double wetMix = driveWetMix(curDrive);
            const auto shapeCh = [&](double xIn, hba::dsp::Oversampler& os,
                                     hba::dsp::MultiShaperAdaa2& shaper) noexcept HBA_NONBLOCKING {
                std::array<float, 8> up{};
                os.up(static_cast<float>(xIn), up.data());
                for (int s = 0; s < osN; ++s) {
                    const double u = static_cast<double>(up[static_cast<std::size_t>(s)]);
                    if (curDrive > kDriveOn) {
                        double dryAl = 0.0;
                        const double wet = shaper.process(u, gain, 0.0, shaperModel, shaperModel, 1.0, dryAl);
                        up[static_cast<std::size_t>(s)] =
                            static_cast<float>(dryAl + wetMix * (wet * kDriveTrim * driveReference_ - dryAl));
                    } else {
                        up[static_cast<std::size_t>(s)] = static_cast<float>(shaper.bypass(u));
                    }
                }
                return static_cast<double>(os.down(up.data()));
            };
            sumL = shapeCh(sumL, oversamplerL_, shaperL_);
            sumR = shapeCh(sumR, oversamplerR_, shaperR_);
        }

        // Mono below kMonoBelowHz (LR4)
        if (subMono) {
            double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
            subSplitL_.process(subCoefs, sumL, loL, hiL);
            subSplitR_.process(subCoefs, sumR, loR, hiR);
            const double monoSub = 0.5 * (loL + loR);
            sumL = monoSub + hiL;
            sumR = monoSub + hiR;
        }

        // DC blocker, output gain, then the 4x true-peak look-ahead limiter (or, with it off, a soft guard)
        const double outGain = outGainSmooth_.step(targetOutGain, smoothFast);
        // The linked detector sees the same pre-expression level as Drive. Follow the oversampler
        // delay first, then carry the gain through the limiter alongside the corresponding samples.
        if (isolated && inputPower_ > 1.0e-20)
            for (int n = 0; n < referenceDelay_.delay(); ++n)
                referenceDelay_.process(1.0 - driveReference_);
        const double reference = 1.0 - referenceDelay_.process(1.0 - driveReference_);
        double finL = dcL_.process(sumL) * outGain / reference;
        double finR = dcR_.process(sumR) * outGain / reference;
        std::array<double, 1> expression{reference};
        limiter_.process(finL, finR, expression, kLimiterCeiling, useLimiter ? 1.0 : 0.0);
        if (!useLimiter) {
            finL = hba::dsp::softGuard(finL, kGuardKnee, kGuardBound);
            finR = hba::dsp::softGuard(finR, kGuardKnee, kGuardBound);
        }

        const float fL = static_cast<float>(finL * expression[0]);
        const float fR = static_cast<float>(finR * expression[0]);
        outL[i] = fL;
        outR[i] = fR;
        blockPeakL = std::max(blockPeakL, std::abs(fL));
        blockPeakR = std::max(blockPeakR, std::abs(fR));
    }
    ppqNow_ = transport_.ppq + static_cast<double>(numSamples) * qps;

    // Live 24-mode energy (the loudest voice per mode)
    for (auto& x : telemetry_.modeEnergy)
        x = 0.0f;
    for (const auto& v : voices_) {
        if (!v.active)
            continue;
        for (int k = 0; k < kModeCount; ++k) {
            const auto ki = static_cast<std::size_t>(k);
            const double amp = std::sqrt(v.modes[ki].re * v.modes[ki].re + v.modes[ki].im * v.modes[ki].im);
            telemetry_.modeEnergy[ki] =
                std::max(telemetry_.modeEnergy[ki], static_cast<float>(std::clamp(amp * 3.8, 0.0, 1.0)));
        }
    }

    telemetry_.peakL = blockPeakL;
    telemetry_.peakR = blockPeakR;
    telemetry_.gainReductionDb =
        static_cast<float>(std::max(0.0, -hba::dsp::gainToDb(std::max(1e-4, limiter_.gain()))));
    telemetry_.active = anyVoiceActive;
    publishSinceHit();
    publishModulation(params, blockPlayed, perfNow);
}

// The modulation as it stands at the end of the block, for the editor.
void Engine::publishModulation(const Params& params, const std::array<double, kModDestCount>& blockPlayed,
                               const Performance& blockPerf) noexcept HBA_NONBLOCKING {
    const Voice* newest = newestVoice();
    ModSourceValues s = macroValues_;
    s[src(ModSource::lfo)] = lfoValue_;
    if (newest != nullptr) {
        voiceSources(*newest, s, true);
    } else {
        s[src(ModSource::env1)] = envelopeValue(curves_[0], 1.0);
        s[src(ModSource::env2)] = envelopeValue(curves_[1], 1.0);
    }
    modSums(routes_, s, telemetry_.route);
    for (std::size_t k = 0; k < s.size(); ++k)
        telemetry_.source[k] = static_cast<float>(s[k]);

    auto& played = telemetry_.played;
    played = params.values;
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        const auto& info = kModDests[d];
        const double value = (info.timing == ModTiming::block || newest == nullptr)
                                 ? blockPlayed[d]
                                 : static_cast<double>(newest->played[d]);
        played[static_cast<std::size_t>(info.param)] = static_cast<float>(hba::core::displayValue(info, value));
    }
    if (newest != nullptr)
        played[static_cast<std::size_t>(ParamId::clapHands)] = static_cast<float>(newest->clap.gaps);
    Performance perfPlayed = blockPerf;
    perfPlayed.punch = static_cast<double>(played[static_cast<std::size_t>(ParamId::punch)]);
    applyPerformance(played, perfPlayed);

    const bool sounding = newest != nullptr && newest->active;
    const double age = sounding ? newest->ageSamples / sampleRate_ : 0.0;
    telemetry_.curvePhase[0] = sounding ? static_cast<float>(envelopePhase(age, newest->env1Ms)) : -1.0f;
    telemetry_.curvePhase[1] = sounding ? static_cast<float>(envelopePhase(age, newest->env2Ms)) : -1.0f;
    telemetry_.curvePhase[2] =
        lfoCfg_[0].shape == static_cast<int>(hba::dsp::LaneWaveform::custom) ? static_cast<float>(lfoPhase_) : -1.0f;
}

} // namespace sb
