// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "engine_helpers.h"
#include "sb/engine.h"

#include <hba/dsp/voice_allocator.h>

#include <algorithm>
#include <cmath>
#include <span>

namespace sb {

double Engine::nextNoise(std::uint32_t& state) noexcept HBA_NONBLOCKING {
    state = state * 1664525u + 1013904223u;
    return static_cast<double>(state) / 2147483648.0 - 1.0;
}

void Engine::startVoice(Voice& v, Articulation art, double vel, double pitchRatio, int midiNote,
                        const Params& params) noexcept HBA_NONBLOCKING {
    ++triggerSeq_;
    v = {};
    v.active = true;
    v.triggerId = triggerSeq_;
    v.midiNote = midiNote;
    v.art = art;
    v.velocity = std::clamp(vel, 0.05, 1.0);
    v.pitchRatio = std::clamp(pitchRatio, 0.125, 8.0);
    v.ageSamples = 0.0;
    v.fadeOutGain = 1.0;
    v.bodyFadeGain = 1.0;
    v.stealing = false;
    v.bodyStealing = false;

    // The hit's sources, and every destination as its routes move it at the hit.
    v.noteSource = noteSourceValue(static_cast<double>(midiNote));
    v.randomSource = randomSourceValue(triggerSeq_);
    v.env1Ms = static_cast<double>(params.real(ParamId::env1Time));
    v.env2Ms = static_cast<double>(params.real(ParamId::env2Time));
    for (int k = 0; k < kMacroCount; ++k)
        macroValues_[static_cast<std::size_t>(macroSource(k))] =
            std::clamp(static_cast<double>(params.real(macroParam(k))), 0.0, 1.0);
    lfoCfg_[0] = lfoConfig(params);
    lfoValue_ = lfoAt(ppqNow_);
    ModSourceValues sources = macroValues_;
    sources[static_cast<std::size_t>(ModSource::lfo)] = lfoValue_;
    voiceSources(v, sources, true);
    const auto sums = modSums(routes_, sources);
    for (std::size_t d = 0; d < kModDests.size(); ++d)
        v.played[d] = static_cast<float>(
            hba::core::applyModulation(kModDests[d], static_cast<double>(params[kModDests[d].param]), sums[d]));
    // The played values are kept as floats for the editor; the engine reads the exact ones.
    const auto exact = [&params, &sums](ParamId id) {
        const auto d = static_cast<std::size_t>(kModDestIndex[static_cast<std::size_t>(id)]);
        return hba::core::applyModulation(kModDests[d], static_cast<double>(params[id]), sums[d]);
    };

    const double hum = std::clamp(exact(ParamId::humanize), 0.0, 1.0);
    const std::uint32_t seedOffset = (hum > 1e-4) ? (triggerSeq_ * 2654435761u) : 0u;
    v.rngL = 0x51a7c3d1u ^ seedOffset;
    v.rngR = 0x9e3779b9u ^ (seedOffset * 3u);

    if (hum > 1e-4) {
        const double r1 = nextNoise(v.rngL);
        const double r2 = nextNoise(v.rngR);
        const double r3 = nextNoise(v.rngL);
        v.humPitchMult = detail::semitoneRatio(r1 * 0.35 * hum);
        v.humDecayMult = std::clamp(1.0 + r2 * 0.14 * hum, 0.75, 1.30);
        v.humStrikeOff = r3 * 0.10 * hum;
    } else {
        v.humPitchMult = 1.0;
        v.humDecayMult = 1.0;
        v.humStrikeOff = 0.0;
    }

    const ArtProfile prof = profileFor(art);
    v.hitTight = exact(ParamId::tight);
    v.hitMetal = exact(ParamId::metal);
    v.force = std::clamp(exact(ParamId::force), 0.0, 1.0);
    v.dynamicsGain = std::pow(v.velocity, exact(ParamId::dynamics));
    v.width = {exact(ParamId::attackWidth), exact(ParamId::widthTime)};
    v.clap = {std::clamp(params.choice(ParamId::clapHands), 0, 3), exact(ParamId::clapGap),
              exact(ParamId::clapTexture)};
    const double tight = v.hitTight;
    const double metal = v.hitMetal;
    const double punch = exact(ParamId::punch);

    // Layer 1: the body starts at its start phase (0..360 deg -> 0..1 cycles), its envelopes' times as the hit
    // takes them.
    {
        const auto& phaseInfo =
            kModDests[static_cast<std::size_t>(kModDestIndex[static_cast<std::size_t>(ParamId::bodyPhase)])];
        const double base = static_cast<double>(params.real(ParamId::bodyPhase));
        const double sum = sums[static_cast<std::size_t>(kModDestIndex[static_cast<std::size_t>(ParamId::bodyPhase)])];
        const double degrees = sum == 0.0 ? base : hba::core::displayValue(phaseInfo, exact(ParamId::bodyPhase));
        v.bodyPhase = std::clamp(degrees / 360.0, 0.0, 1.0);
    }
    v.fmPhase = 0.0;
    v.bodyEnv = 1.0;
    v.dropU = 0.0;
    v.dropStep = 1.0 / (perf::dropSeconds(exact(ParamId::pitchTime), punch) * sampleRate_);
    const double bodyDecaySec = perf::bodyTauSeconds(exact(ParamId::bodyDecay), tight);
    v.bodyDecayCoef = std::exp(
        -1.0 / (std::max(kBodyTauFloorSeconds, bodyDecaySec * prof.bodyDecayMult * v.humDecayMult) * sampleRate_));

    // Layer 2: the 24 modes from the shell's geometry, Metal and the routes as the hit takes them
    const auto model = static_cast<ShellModel>(std::clamp(params.choice(ParamId::shellModel), 0, 5));
    v.malletType = static_cast<MalletType>(std::clamp(params.choice(ParamId::malletType), 0, 5));
    const ModalGeometry& geom = modalGeometry(model);

    const double bodyHz = std::clamp(exact(ParamId::bodyHz), 32.0, 360.0) * v.pitchRatio * v.humPitchMult;
    const double shellTuneSt = perf::shellTuneSt(exact(ParamId::shellTune), metal) + prof.shellPitchSt;
    const double shellRootHz = shellRoot(bodyHz, shellTuneSt);
    const double stretch = perf::shellStretch(exact(ParamId::shellStretch), metal);
    const double strikePos =
        std::clamp(perf::strikePos(exact(ParamId::strikePos), metal) + prof.strikeShift + v.humStrikeOff, 0.0, 1.0);
    const double baseDecaySec = perf::shellTauSeconds(exact(ParamId::shellDecay), tight, metal) * v.humDecayMult;
    const double hiDamp = perf::shellDamp(exact(ParamId::shellDamp), metal);
    const double spread = perf::shellSpread(exact(ParamId::shellSpread), metal);

    // Modes are balanced over the same set at every rate (those below kShellBalanceHz) and played below the
    // ceiling the rate allows, so the shell's level does not change with the rate.
    const double ceilingHz = shellModeCeilingHz(sampleRate_);
    double weightSum = 0.0;
    for (int k = 0; k < kModeCount; ++k) {
        const auto ki = static_cast<std::size_t>(k);
        auto& m = v.modes[ki];
        const double ratio = stretchedRatio(geom.ratios[ki], stretch);
        const double freq = shellRootHz * ratio;
        m.baseFreqHz = freq;
        m.re = 0.0;
        m.im = 0.0;

        if (freq >= kShellBalanceHz) {
            m.excWeight = 0.0;
            m.decayCoef = 0.9;
            continue;
        }
        const double exc = strikeModeWeight(geom.gains[ki], geom.radialOrder[ki], geom.angularOrder[ki], strikePos);
        weightSum += exc * exc;
        if (freq >= ceilingHz) {
            m.excWeight = 0.0;
            m.decayCoef = 0.9;
            continue;
        }

        const double w = hba::dsp::kTwoPi * freq / sampleRate_;
        m.cosW = std::cos(w);
        m.sinW = std::sin(w);

        const double modeTau = std::max(kModeTauFloorSeconds, baseDecaySec / modeDecayDivisor(ratio, hiDamp));
        m.decayCoef = std::exp(-1.0 / (modeTau * sampleRate_));
        m.excWeight = exc;

        const double pan = modePan(k, spread);
        m.gainL = std::cos((pan + 1.0) * 0.25 * hba::dsp::kPi);
        m.gainR = std::sin((pan + 1.0) * 0.25 * hba::dsp::kPi);
    }
    const double normShell = 1.0 / std::sqrt(std::max(0.5, weightSum));
    for (auto& m : v.modes)
        m.excWeight *= normShell;

    v.shellEnergy = 1.0;
    v.malletChirpPhase = 0.0;

    // Layer 3: Wire + Click exciter
    v.wireEnv = 1.0;
    v.clickEnv = 1.0;
    v.duckEnv = 1.0;
    const double wireDecaySec = perf::wireTauSeconds(exact(ParamId::wireDecay), tight);
    v.wireDecayCoef = std::exp(
        -1.0 / (std::max(kWireTauFloorSeconds, wireDecaySec * prof.wireDecayMult * v.humDecayMult) * sampleRate_));
    v.duckDecayCoef = std::exp(-1.0 / (perf::duckTauSeconds(exact(ParamId::wireDuckMs)) * sampleRate_));
    v.crushHoldL = 0.0;
    v.crushHoldR = 0.0;
    v.crushPhase = 0.0;

    // What it reads every sample, as the hit takes it (each block sets it again)
    {
        const auto solo = static_cast<LayerSolo>(std::clamp(params.choice(ParamId::layerSolo), 0, 3));
        LayerGates gates;
        gates.body = (solo == LayerSolo::none) ? !params.flag(ParamId::bodyMute) : (solo == LayerSolo::body);
        gates.shell = (solo == LayerSolo::none) ? !params.flag(ParamId::shellMute) : (solo == LayerSolo::shell);
        gates.wire = (solo == LayerSolo::none) ? !params.flag(ParamId::wireMute) : (solo == LayerSolo::wire);
        ToneValues tone{};
        tone[static_cast<std::size_t>(Tone::bodyHz)] = exact(ParamId::bodyHz);
        tone[static_cast<std::size_t>(Tone::pitchDrop)] = exact(ParamId::pitchDrop);
        tone[static_cast<std::size_t>(Tone::pitchCurve)] = exact(ParamId::pitchCurve);
        tone[static_cast<std::size_t>(Tone::bodyFm)] = exact(ParamId::bodyFm);
        tone[static_cast<std::size_t>(Tone::bodyFmRatio)] = exact(ParamId::bodyFmRatio);
        tone[static_cast<std::size_t>(Tone::bodyLevel)] = exact(ParamId::bodyLevel);
        tone[static_cast<std::size_t>(Tone::shellTension)] = exact(ParamId::shellTension);
        tone[static_cast<std::size_t>(Tone::shellLevel)] = exact(ParamId::shellLevel);
        tone[static_cast<std::size_t>(Tone::wireBuzz)] = exact(ParamId::wireBuzz);
        tone[static_cast<std::size_t>(Tone::clickAmt)] = exact(ParamId::clickAmt);
        tone[static_cast<std::size_t>(Tone::clickTone)] = exact(ParamId::clickTone);
        tone[static_cast<std::size_t>(Tone::wireDuck)] = exact(ParamId::wireDuck);
        tone[static_cast<std::size_t>(Tone::wireTone)] = exact(ParamId::wireTone);
        tone[static_cast<std::size_t>(Tone::wireWidth)] = exact(ParamId::wireWidth);
        tone[static_cast<std::size_t>(Tone::wireLevel)] = exact(ParamId::wireLevel);
        tone[static_cast<std::size_t>(Tone::punch)] = punch;
        blockWireColor_ = static_cast<WireColor>(std::clamp(params.choice(ParamId::wireColor), 0, 2));
        v.tone = toneOf(tone, metal, gates);
        setToneFilters(v, true, true);
    }

    // Measure this hit's lock afresh
    measuringLock_ = true;
    lockSample_ = 0;
    lockBandBodySq_ = 0.0;
    lockBandOtherSq_ = 0.0;
    lockBandSumSq_ = 0.0;
    lockLpBody_ = 0.0;
    lockLpOther_ = 0.0;

    telemetry_.lastFundamentalHz = static_cast<float>(bodyHz);
    telemetry_.lastVelocity = static_cast<float>(v.velocity);
    telemetry_.lastArticulation = static_cast<int>(art);
    telemetry_.triggerCount = triggerSeq_;
}

void Engine::releaseVoice(Voice& v) noexcept HBA_NONBLOCKING {
    // A free release slot, else the one that has faded furthest.
    auto slot = static_cast<std::size_t>(kMaxVoices);
    double quietest = 2.0;
    for (auto r = static_cast<std::size_t>(kMaxVoices); r < voices_.size(); ++r) {
        const double g = voices_[r].active ? voices_[r].fadeOutGain : -1.0;
        if (g < quietest) {
            quietest = g;
            slot = r;
        }
    }
    auto& rv = voices_[slot];
    rv = v;
    rv.stealing = false;
    rv.releaseStep = std::max(rv.fadeOutGain, 1.0e-6) / std::max(1.0, kStealFadeSeconds * sampleRate_);
}

void Engine::trigger(Articulation art, float velocity, float pitchRatio, int note) noexcept HBA_NONBLOCKING {
    // The voices stand still while bypassed: a hit started now would play when the bypass ends, long after it was
    // struck.
    if (cachedParams_.flag(ParamId::bypass))
        return;

    // The first free voice, else the oldest: the most samples since its hit.
    const int chosen = static_cast<int>(hba::dsp::chooseVoice(
        std::span(voices_).first<kMaxVoices>(), [](const Voice& v) { return !v.active; },
        [](const Voice& v) { return -v.ageSamples; }));

    // All voices busy: the oldest keeps ringing in a release slot and fades out instead of being cut.
    if (voices_[static_cast<std::size_t>(chosen)].active)
        releaseVoice(voices_[static_cast<std::size_t>(chosen)]);

    const auto choke = static_cast<ChokeMode>(std::clamp(cachedParams_.choice(ParamId::chokeMode), 0, 2));
    for (int i = 0; i < kMaxVoices; ++i) {
        if (i == chosen || !voices_[static_cast<std::size_t>(i)].active)
            continue;
        if (choke == ChokeMode::mono) {
            voices_[static_cast<std::size_t>(i)].stealing = true;
        } else if (choke == ChokeMode::splitSub) {
            voices_[static_cast<std::size_t>(i)].bodyStealing = true;
        }
    }

    // A retriggered LFO restarts with the hit.
    sinceHit_ = 0;
    quartersSinceHit_ = 0.0;
    startVoice(voices_[static_cast<std::size_t>(chosen)], art, static_cast<double>(velocity),
               static_cast<double>(pitchRatio), note, cachedParams_);
}

void Engine::noteOn(int midiNote, float velocity, const Params& params) noexcept HBA_NONBLOCKING {
    cachedParams_ = params;

    const auto mode = static_cast<KeyTrackMode>(std::clamp(params.choice(ParamId::keyTrack), 0, 1));
    if (mode == KeyTrackMode::chromatic) {
        const double ratio = detail::semitoneRatio(static_cast<double>(midiNote - 60));
        trigger(Articulation::main, velocity, static_cast<float>(ratio), midiNote);
        return;
    }

    const int pc = ((midiNote % 12) + 12) % 12;
    Articulation art = Articulation::main;
    if (pc == 1)
        art = Articulation::ghost;
    else if (pc == 2)
        art = Articulation::rim;
    else if (pc == 3 || pc == 4)
        art = Articulation::roll;
    else if (velocity < params.real(ParamId::ghostBelow))
        art = Articulation::ghost;

    trigger(art, velocity, 1.0f, midiNote);
}

void Engine::noteOff(int) noexcept HBA_NONBLOCKING {}

void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    for (auto& v : voices_)
        v.stealing = true;
}

} // namespace sb
