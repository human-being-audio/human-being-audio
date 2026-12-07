// SPDX-License-Identifier: AGPL-3.0-or-later
#include "rc/engine.h"

#include "capture_ring.h"
#include "space_stage.h"
#include "transient_kit.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/ballistic.h>
#include <hba/dsp/character.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/pitch.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace rc {

namespace {

constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kPi = 3.14159265358979323846;

struct GrainVoice {
    bool active = false;
    bool fromLive = false;
    bool reverse = false;
    bool windowed = false;
    int kitIndex = 0;
    double pos = 0.0;
    double step = 1.0;
    double envPos = 0.0;
    double envLen = 1000.0;
    double gain = 1.0;
    double panL = 1.0;
    double panR = 1.0;
    double fusionAtLaunch = 0.0;
};

double carrierSample(CarrierTone tone, double rad, double instHz, double sampleRate) noexcept RC_NONBLOCKING {
    switch (tone) {
    case CarrierTone::pure:
        return 0.85 * std::sin(rad) + 0.22 * std::sin(2.0 * rad);
    case CarrierTone::growl: {
        const double stack =
            std::sin(rad) + 0.46 * std::sin(2.0 * rad) + 0.24 * std::sin(3.0 * rad) + 0.12 * std::sin(4.0 * rad);
        return 0.62 * std::tanh(1.45 * stack);
    }
    case CarrierTone::saw: {
        // Band-limited additive saw locked directly to the ballistic phase clock (zero aliasing).
        const double nyq = 0.42 * sampleRate;
        double sum = 0.0;
        for (int k = 1; k <= 8; ++k) {
            const double fh = static_cast<double>(k) * instHz;
            if (fh >= nyq)
                break;
            const double roll = std::clamp((nyq - fh) / (0.12 * nyq), 0.0, 1.0);
            sum += (roll / static_cast<double>(k)) * std::sin(static_cast<double>(k) * rad);
        }
        return 0.72 * sum;
    }
    case CarrierTone::metal: {
        const double mod = 0.82 * std::sin(2.756 * rad);
        return 0.68 * std::sin(rad + mod) + 0.28 * std::sin(3.0 * rad);
    }
    }
    return std::sin(rad);
}

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int maxBlockSize = 512;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    hba::dsp::LaneClock tickClock{};
    ModConfigs modCfg{};
    double freeSec = 0.0;
    double noteAgeSec = 0.0;
    double noteAgePpq = 0.0;
    double releaseNotePpq = -1.0;
    std::uint32_t noteSeed = 1u;
    ModSourceValues modSources{};
    ModSums modSumsState{};
    Matrix::Sends modSends{};
    Params played = Params::defaults();

    hba::dsp::NoteStack noteStack{};
    bool noteHeld = false;
    int activeMidiNote = 41;
    bool midiTriggerPending = false;
    bool useMidiTarget = false;
    double midiTargetNote = 41.0;
    double smoothTargetNote = 41.0;
    float lastParamTargetNote = 41.0f;
    float pitchBendSemitones = 0.0f;
    float modWheel = 0.0f;
    float timbre = 0.0f;
    float aftertouch = 0.0f;

    hba::dsp::BallisticSolver solver{};
    TransientKit kit{};
    CaptureRing capture{};
    SpaceStage space{};

    std::array<GrainVoice, 16> voices{};
    int nextVoice = 0;
    bool midiSustaining = false;
    double sustainPhase = 0.0;
    int sustainLastInt = -1;
    double currentInstHz = 11.6;
    double currentFusion = 0.0;
    double lastLandingErrMs = 0.0;
    double lastSubCorr = 1.0;

    bool prevFireParam = false;
    bool prevLatchParam = false;
    bool prevInAutoWindow = false;
    double freePpq = 0.0;

    // Smoothers & DSP states
    double phraseGate = 0.0;
    double filterGate = 0.0;
    double rmsTrack = 0.04;
    double envFollower = 0.0;
    double subCorrSumLR = 0.0;
    double subCorrSumL2 = 1.0e-8;
    double subCorrSumR2 = 1.0e-8;

    hba::dsp::Lr4Split subSplitL{};
    hba::dsp::Lr4Split subSplitR{};
    hba::dsp::Lr4Split postSubSplitL{};
    hba::dsp::Lr4Split postSubSplitR{};
    hba::dsp::SvfCoefs subSplitCoefs{};
    double lastSubSplitHz = -1.0;

    hba::dsp::FilterRate filterRate{};
    hba::dsp::FilterCoefs filterCoefs{};
    hba::dsp::Filter filterL{};
    hba::dsp::Filter filterR{};

    hba::dsp::Adaa2<hba::dsp::TanhShaper> satL{};
    hba::dsp::Adaa2<hba::dsp::TanhShaper> satR{};
    hba::dsp::CharacterStage charDisp{};
    hba::dsp::CharacterStage charAir{};

    int controlCounter = 0;
    double motionScale = 1.0;

    // Smoothed meter values
    double inPeakL = 0.0;
    double inPeakR = 0.0;
    double outPeakL = 0.0;
    double outPeakR = 0.0;
    double grDb = 0.0;

    TelemetrySnapshot tel{};

    void prepare(double sr, int maxBlock) {
        sampleRate = std::max(sr, 8000.0);
        maxBlockSize = std::max(maxBlock, 16);
        solver.prepare(sampleRate);
        kit.prepare(sampleRate);
        capture.prepare(sampleRate);
        space.prepare(sampleRate);
        filterRate = hba::dsp::FilterRate::make(sampleRate);
        filterL.prepare(sampleRate);
        filterR.prepare(sampleRate);
        charDisp.prepare(sampleRate);
        charAir.prepare(sampleRate);
        reset();
    }

    void reset() noexcept RC_NONBLOCKING {
        solver.reset();
        capture.reset();
        space.reset();
        for (auto& v : voices)
            v = {};
        nextVoice = 0;
        midiSustaining = false;
        sustainPhase = 0.0;
        sustainLastInt = -1;
        currentInstHz = 11.6;
        currentFusion = 0.0;
        lastLandingErrMs = 0.0;
        lastSubCorr = 1.0;
        prevFireParam = false;
        prevLatchParam = false;
        prevInAutoWindow = false;
        freePpq = 0.0;
        phraseGate = 0.0;
        filterGate = 0.0;
        rmsTrack = 0.04;
        envFollower = 0.0;
        subCorrSumLR = 0.0;
        subCorrSumL2 = 1.0e-8;
        subCorrSumR2 = 1.0e-8;
        subSplitL.reset();
        subSplitR.reset();
        postSubSplitL.reset();
        postSubSplitR.reset();
        lastSubSplitHz = -1.0;
        filterL.reset();
        filterR.reset();
        satL.reset();
        satR.reset();
        charDisp.reset();
        charAir.reset();
        noteStack.clear();
        noteHeld = false;
        midiTriggerPending = false;
        useMidiTarget = false;
        tickClock = {};
        freeSec = 0.0;
        noteAgeSec = 0.0;
        noteAgePpq = 0.0;
        releaseNotePpq = -1.0;
        modSources = {};
        modSumsState = {};
        modSends = {};
        controlCounter = 0;
        inPeakL = inPeakR = outPeakL = outPeakR = grDb = 0.0;
        tel = {};
        tel.sampleRate = static_cast<float>(sampleRate);
        tel.hitWave = kit.wavePreview(0);
    }

    bool useLiveCapture(const Params& p) const noexcept RC_NONBLOCKING {
        const auto mode = static_cast<SourceMode>(p.choice(ParamId::source));
        if (mode == SourceMode::internal)
            return false;
        if (mode == SourceMode::live)
            return capture.hasLiveHit();
        return capture.hasLiveHit();
    }

    double currentRefRms(const Params& p) const noexcept RC_NONBLOCKING {
        if (useLiveCapture(p))
            return capture.latchedRms();
        return kit.refRms(p.choice(ParamId::kitHit));
    }

    void fireGrain(const Params& p, double instHz, double fusion, double triggerFrac) noexcept RC_NONBLOCKING {
        const auto mode = static_cast<SourceMode>(p.choice(ParamId::source));
        const bool live = useLiveCapture(p);
        if (mode == SourceMode::live && !live)
            return;

        const int hitLen = live ? capture.hitLength() : kit.length();
        if (hitLen < 64)
            return;

        auto& v = voices[static_cast<std::size_t>(nextVoice)];
        const int voiceIdx = nextVoice;
        nextVoice = (nextVoice + 1) % static_cast<int>(voices.size());

        const double grainWidth = std::clamp(static_cast<double>(p[ParamId::grainWidth]), 0.50, 2.50);
        const double psolaLen = std::clamp(grainWidth * sampleRate / std::max(instHz, 10.0), 0.006 * sampleRate,
                                           static_cast<double>(hitLen));
        const double fullLen = static_cast<double>(hitLen);
        const double envLen = fullLen * (1.0 - fusion) + psolaLen * fusion;

        const double pitchSemi =
            static_cast<double>(p[ParamId::grainPitch]) + static_cast<double>(p[ParamId::pitchTrack]) * 12.0 * fusion;
        const double step = std::clamp(std::exp2(pitchSemi / 12.0), 0.25, 4.0);
        const double startOff =
            std::clamp(static_cast<double>(p[ParamId::captureStart]) * 0.001 * sampleRate, 0.0, fullLen * 0.70);

        const bool rev = p.flag(ParamId::reverse);
        v.active = true;
        v.fromLive = live;
        v.reverse = rev;
        v.windowed = (fusion > 0.02 || rev);
        v.kitIndex = p.choice(ParamId::kitHit);
        v.step = step;
        v.envPos = 0.0;
        v.envLen = std::max(64.0, envLen);
        v.fusionAtLaunch = fusion;

        if (!rev) {
            v.pos = std::clamp(startOff + (1.0 - triggerFrac) * step, 0.0, static_cast<double>(hitLen - 2));
        } else {
            const double revStart = std::min(static_cast<double>(hitLen - 2), startOff + v.envLen * step);
            v.pos = std::max(0.0, revStart - (1.0 - triggerFrac) * step);
        }

        // Exact overlap-density RMS normalization smoothly bridging incoherent (sqrt) to coherent (linear) overlap,
        // with +2.2 dB discrete transient punch so early rhythmic pillars match the dry drum bus weight.
        const double overlap = std::max(1.0, instHz * (v.envLen / sampleRate) * 0.52);
        const double expNorm = 0.50 + 0.28 * fusion;
        const double discretePunch = 1.28 - 0.28 * fusion;
        v.gain = discretePunch / std::pow(overlap, expNorm);

        // Subtle alternating stereo grain scatter in discrete regime; collapses smoothly on fusion.
        const double scatter = 0.26 * (1.0 - 0.55 * fusion) * ((voiceIdx & 1) == 0 ? 1.0 : -1.0);
        const double angle = (0.5 + scatter) * (0.5 * kPi);
        v.panL = std::cos(angle) * 1.41421356237;
        v.panR = std::sin(angle) * 1.41421356237;
    }

    void launchPhrase(const Params& p, double bpm, double durationBeats) noexcept RC_NONBLOCKING {
        if (!p.flag(ParamId::freeze))
            capture.latchCurrent();
        const double safeBpm = std::clamp(bpm, 30.0, 300.0);
        const double durSec = std::max(0.05, durationBeats * 60.0 / safeBpm);
        const auto durFrames =
            std::max<std::int64_t>(128, static_cast<std::int64_t>(std::llround(durSec * sampleRate)));
        const double noteUse =
            useMidiTarget ? std::clamp(smoothTargetNote + static_cast<double>(pitchBendSemitones), 24.0, 84.0)
                          : (static_cast<double>(p[ParamId::targetNote]) + static_cast<double>(pitchBendSemitones));
        const auto bp = p.ballisticParams(safeBpm, noteUse);
        solver.launch(durFrames, bp);
        midiSustaining = false;
        sustainLastInt = -1;
        rmsTrack = currentRefRms(p) * currentRefRms(p);
    }

    void updateControl(const Params& baseParams, double bpm, double ppq, bool /*playing*/) noexcept RC_NONBLOCKING {
        const double dtSec = static_cast<double>(kControlInterval) / sampleRate;
        const double beatsAdvance = dtSec * (bpm / 60.0);
        freeSec += dtSec;
        noteAgeSec += dtSec;
        noteAgePpq += beatsAdvance;

        tickClock.freeSec = freeSec;
        tickClock.noteSec = noteAgeSec;
        tickClock.hostPpq = ppq;
        tickClock.notePpq = noteAgePpq;
        tickClock.releasePpq = noteHeld ? -1.0 : releaseNotePpq;
        tickClock.seed = noteSeed;

        modSources[static_cast<std::size_t>(ModSource::off)] = 0.0;
        modSources[static_cast<std::size_t>(ModSource::env)] = std::clamp(envFollower, 0.0, 1.0);
        modSources[static_cast<std::size_t>(ModSource::fusion)] = std::clamp(currentFusion, 0.0, 1.0);
        modSources[static_cast<std::size_t>(ModSource::key)] = keySourceValue(activeMidiNote);
        modSources[static_cast<std::size_t>(ModSource::bend)] = bendSourceValue(pitchBendSemitones);
        modSources[static_cast<std::size_t>(ModSource::wheel)] = static_cast<double>(modWheel);
        modSources[static_cast<std::size_t>(ModSource::slide)] = static_cast<double>(timbre) * 2.0 - 1.0;
        modSources[static_cast<std::size_t>(ModSource::pressure)] = static_cast<double>(aftertouch);
        for (int m = 0; m < kMacroCount; ++m)
            modSources[static_cast<std::size_t>(macroSource(m))] = static_cast<double>(baseParams[macroParam(m)]);

        modCfg = runModulators(baseParams, routes, curves, tickClock, modSources, motionScale);
        modSumsState = modSums(routes, modSources, modSends);
        played = playedParams(baseParams, modSumsState);
    }

    void processBlock(const Params& baseParams, const Transport& transport, float* left, float* right, int numSamples,
                      const float* scLeft, const float* scRight) noexcept RC_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (numSamples <= 0 || left == nullptr || right == nullptr)
            return;

        const double bpm = (transport.playing && transport.bpm >= 30.0 && transport.bpm <= 300.0)
                               ? transport.bpm
                               : static_cast<double>(baseParams[ParamId::internalBpm]);
        const double beatsPerSample = bpm / 60.0 / sampleRate;

        const double envAtkAlpha =
            1.0 - std::exp(-kFollowerTimeConstants /
                           (std::max(1.0, static_cast<double>(baseParams[ParamId::envAttack])) * 0.001 * sampleRate));
        const double envRelAlpha =
            1.0 - std::exp(-kFollowerTimeConstants /
                           (std::max(5.0, static_cast<double>(baseParams[ParamId::envRelease])) * 0.001 * sampleRate));
        const double envSensGain = hba::dsp::dbToGain(static_cast<double>(baseParams[ParamId::envSens]));
        const bool envFromSc =
            static_cast<EnvSource>(baseParams.choice(ParamId::envSource)) == EnvSource::sidechain && scLeft != nullptr;

        const double gateAlpha = 1.0 - std::exp(-1.0 / (0.0025 * sampleRate));
        const double rmsAlpha = 1.0 - std::exp(-1.0 / (0.018 * sampleRate));
        const double meterDecay = std::exp(-1.0 / (0.18 * sampleRate));
        const double corrAlpha = 1.0 - std::exp(-1.0 / (0.060 * sampleRate));
        const double inputGainLin = hba::dsp::dbToGain(static_cast<double>(baseParams[ParamId::inputGain]));
        const double audioThreshLin = hba::dsp::dbToGain(static_cast<double>(baseParams[ParamId::audioThresh]));

        double blockMaxInL = 0.0, blockMaxInR = 0.0;
        double blockMaxOutL = 0.0, blockMaxOutR = 0.0;
        double blockMaxGrDb = 0.0;

        for (int i = 0; i < numSamples; ++i) {
            const double ppqNow =
                transport.playing ? (transport.ppq + static_cast<double>(i) * beatsPerSample) : freePpq;
            if (!transport.playing)
                freePpq += beatsPerSample;

            if (controlCounter <= 0) {
                updateControl(baseParams, bpm, ppqNow, transport.playing);
                controlCounter = kControlInterval;
            }
            --controlCounter;

            const double inL = static_cast<double>(left[i]) * inputGainLin;
            const double inR = static_cast<double>(right[i]) * inputGainLin;
            blockMaxInL = std::max(blockMaxInL, std::abs(inL));
            blockMaxInR = std::max(blockMaxInR, std::abs(inR));

            // Envelope follower (input or sidechain).
            const double envSrcL = envFromSc ? static_cast<double>(scLeft[i]) : inL;
            const double envSrcR =
                (envFromSc && scRight != nullptr) ? static_cast<double>(scRight[i]) : (envFromSc ? envSrcL : inR);
            const double envIn = 0.5 * (std::abs(envSrcL) + std::abs(envSrcR)) * envSensGain;
            envFollower += (envIn > envFollower ? envAtkAlpha : envRelAlpha) * (envIn - envFollower);

            // Feed rolling transient capture ring.
            const bool audioOnset = capture.push(static_cast<float>(inL), static_cast<float>(inR), audioThreshLin,
                                                 played.flag(ParamId::freeze));

            // Smooth target MIDI pitch glide (if Target Pitch parameter moves, release any latched MIDI note target).
            const float paramNoteNow = baseParams[ParamId::targetNote];
            if (std::abs(paramNoteNow - lastParamTargetNote) > 0.01f) {
                lastParamTargetNote = paramNoteNow;
                if (!noteHeld)
                    useMidiTarget = false;
            }
            const double targetNoteMod =
                static_cast<double>(played[ParamId::targetNote] - baseParams[ParamId::targetNote]);
            const double wantNote = useMidiTarget ? std::clamp(midiTargetNote + targetNoteMod, 24.0, 84.0)
                                                  : static_cast<double>(played[ParamId::targetNote]);
            const double glideMs = std::max(0.0, static_cast<double>(played[ParamId::glideMs]));
            if (glideMs <= 0.1) {
                smoothTargetNote = wantNote;
            } else {
                const double gAlpha = 1.0 - std::exp(-kFollowerTimeConstants / (glideMs * 0.001 * sampleRate));
                smoothTargetNote += gAlpha * (wantNote - smoothTargetNote);
            }

            // Trigger & phrase scheduling.
            const auto trigMode = static_cast<TriggerMode>(played.choice(ParamId::trigger));
            const auto shape = static_cast<Shape>(played.choice(ParamId::shape));
            const double spanBeats = resolvedSpanBeats(played.choice(ParamId::span));
            const double cycleBeats = std::max(spanBeats, resolvedCycleBeats(played.choice(ParamId::cycle)));

            const bool fireNow = played.flag(ParamId::fire);
            const bool latchNow = played.flag(ParamId::latch);
            const bool fireEdge = (fireNow && !prevFireParam) || (latchNow && !prevLatchParam) || midiTriggerPending;
            prevFireParam = fireNow;
            prevLatchParam = latchNow;
            midiTriggerPending = false;
            const bool heldNow = fireNow || latchNow || noteHeld;

            // Auto Bar window detection: final spanBeats of each cycleBeats.
            double cycPos = std::fmod(ppqNow, cycleBeats);
            if (cycPos < 0.0)
                cycPos += cycleBeats;
            const double winStart = std::max(0.0, cycleBeats - spanBeats);
            const bool inAutoWin = (trigMode == TriggerMode::autoBar) && (cycPos >= winStart);
            const bool enteredAutoWin = inAutoWin && !prevInAutoWindow;
            prevInAutoWindow = inAutoWin;

            if (fireEdge) {
                double durBeats = spanBeats;
                // Quantize end of phrase cleanly to next bar/beat boundary when host transport plays in Perform mode.
                if (transport.playing && trigMode == TriggerMode::perform && shape != Shape::stutter &&
                    spanBeats >= 1.0) {
                    const double grid = spanBeats >= 4.0 ? 4.0 : spanBeats;
                    const double nextBound = (std::floor(ppqNow / grid) + 1.0) * grid;
                    const double rem = nextBound - ppqNow;
                    if (rem >= 0.45 * spanBeats && rem <= 1.25 * spanBeats)
                        durBeats = rem;
                }
                launchPhrase(played, bpm, durBeats);
            } else if (enteredAutoWin) {
                const double rem = std::max(0.125, cycleBeats - cycPos);
                launchPhrase(played, bpm, rem);
            } else if (trigMode == TriggerMode::audio && audioOnset && !solver.active()) {
                launchPhrase(played, bpm, spanBeats);
            } else if (trigMode == TriggerMode::perform && heldNow && !solver.active() && !midiSustaining) {
                launchPhrase(played, bpm, spanBeats);
            }

            // Release stutter or MIDI sustain cleanly when gate lifts.
            if (shape == Shape::stutter && solver.active() && !heldNow && trigMode != TriggerMode::autoBar)
                solver.stop();
            if (midiSustaining && !noteHeld && !latchNow)
                midiSustaining = false;

            // Step closed-loop ballistic integrator or active MIDI apex sustain.
            const double effectiveNote = smoothTargetNote + static_cast<double>(pitchBendSemitones);
            const auto liveBp = played.ballisticParams(bpm, effectiveNote);
            bool phraseSounding = false;
            double activePhase = 0.0;

            if (solver.active()) {
                phraseSounding = true;
                const auto st = solver.step(liveBp);
                currentInstHz = st.instHz;
                currentFusion = st.fusion;
                activePhase = st.phase;
                if (st.triggered)
                    fireGrain(played, st.instHz, st.fusion, st.triggerFrac);
                if (st.finished) {
                    const double res = std::abs(static_cast<double>(solver.targetHits()) - solver.phase());
                    const double errSmp = res / std::max(st.instHz / sampleRate, 1.0e-9);
                    lastLandingErrMs = errSmp * 1000.0 / sampleRate;
                    // In MIDI mode holding a key in Accel/Gravity sustains the fused pitch seamlessly!
                    const bool holdIntoSustain =
                        (trigMode == TriggerMode::midi && noteHeld) &&
                        (shape == Shape::accel || (shape == Shape::gravity && liveBp.curve >= -0.02));
                    if (holdIntoSustain) {
                        midiSustaining = true;
                        sustainPhase = solver.phase();
                        sustainLastInt = static_cast<int>(std::floor(sustainPhase + 1.0e-9));
                    }
                }
            } else if (midiSustaining) {
                phraseSounding = true;
                currentInstHz = liveBp.targetHz;
                currentFusion = hba::dsp::fusionAmountForHz(currentInstHz);
                activePhase = sustainPhase;
                const double dPh = currentInstHz / sampleRate;
                const int curInt = static_cast<int>(std::floor(sustainPhase + 1.0e-9));
                if (curInt > sustainLastInt) {
                    sustainLastInt = curInt;
                    const double over = sustainPhase - static_cast<double>(curInt);
                    const double frac = std::clamp(1.0 - over / std::max(dPh, 1.0e-9), 0.0, 0.999999);
                    fireGrain(played, currentInstHz, currentFusion, frac);
                }
                sustainPhase += dPh;
            } else {
                currentFusion *= (1.0 - gateAlpha);
            }

            // Smooth 2.5 ms phrase gate and 20 ms filter/saturation gate (prevents ladder thermal noise floor
            // from leaking into idle dry pass-through or keeping SpaceStage above -90 dBFS).
            phraseGate += gateAlpha * ((phraseSounding ? 1.0 : 0.0) - phraseGate);
            const double fgTarget = (phraseSounding || phraseGate > 1.0e-4) ? 1.0 : 0.0;
            const double fgAlpha = fgTarget > filterGate ? (1.0 - std::exp(-1.0 / (0.001 * sampleRate)))
                                                         : (1.0 - std::exp(-1.0 / (0.025 * sampleRate)));
            filterGate += fgAlpha * (fgTarget - filterGate);
            if (filterGate < 1.0e-6)
                filterGate = 0.0;

            // Render active PSOLA grain pool.
            double gL = 0.0;
            double gR = 0.0;
            if (phraseGate > 1.0e-5) {
                for (auto& v : voices) {
                    if (!v.active)
                        continue;
                    if (v.envPos >= v.envLen || v.pos < 0.0) {
                        v.active = false;
                        continue;
                    }
                    double sL = 0.0;
                    double sR = 0.0;
                    if (v.fromLive)
                        capture.readHermite(v.pos, sL, sR);
                    else
                        kit.readHermite(v.kitIndex, v.pos, sL, sR);

                    const double xw = v.envPos / std::max(v.envLen, 1.0);
                    double win = 1.0;
                    if (v.windowed) {
                        const double atkFrac = 0.025 + 0.14 * v.fusionAtLaunch;
                        const double relFrac = 0.32 + 0.46 * v.fusionAtLaunch;
                        if (xw < atkFrac)
                            win = 0.5 * (1.0 - std::cos(kPi * xw / atkFrac));
                        else if (xw > 1.0 - relFrac)
                            win = 0.5 * (1.0 + std::cos(kPi * (xw - (1.0 - relFrac)) / relFrac));
                    } else {
                        win = std::min(1.0, v.envPos / (0.0005 * sampleRate));
                    }

                    const double env = win * v.gain;
                    gL += env * sL * v.panL;
                    gR += env * sR * v.panR;
                    v.pos += v.reverse ? -v.step : v.step;
                    v.envPos += 1.0;
                }

                // Soft RMS stabilizer keeping discrete->fused loudness rock-steady across 18..62 Hz.
                const double refRms = currentRefRms(played);
                const double instPow = 0.5 * (gL * gL + gR * gR);
                rmsTrack += rmsAlpha * (instPow - rmsTrack);
                const double curRms = std::sqrt(std::max(rmsTrack, 1.0e-8));
                const double stabTarget = std::clamp(refRms / std::max(curRms, refRms * 0.45), 0.50, 1.40);
                const double stabGain = 1.0 + currentFusion * (stabTarget - 1.0);
                gL *= stabGain;
                gR *= stabGain;
            } else {
                for (auto& v : voices)
                    v.active = false;
            }

            // LR4 sub split for sub-safe mono anchoring and stereo scatter.
            const double splitHz = std::clamp(static_cast<double>(played[ParamId::subSplitHz]), 50.0, 220.0);
            if (std::abs(splitHz - lastSubSplitHz) > 0.25) {
                subSplitCoefs = hba::dsp::butterworth(splitHz, sampleRate);
                lastSubSplitHz = splitHz;
            }
            double snLowL = 0.0, snHiL = 0.0, snLowR = 0.0, snHiR = 0.0;
            subSplitL.process(subSplitCoefs, gL * phraseGate, snLowL, snHiL);
            subSplitR.process(subSplitCoefs, gR * phraseGate, snLowR, snHiR);

            // Single-clock phase-synchronous harmonic carrier & mono sub anchor (zero beating!).
            const double refRms = currentRefRms(played);
            const double rad = kTwoPi * activePhase;
            const auto tone = static_cast<CarrierTone>(played.choice(ParamId::carrierTone));
            const double fusionDrive = std::clamp(static_cast<double>(played[ParamId::fusionDrive]), 0.0, 1.0);
            const double subLevel = std::clamp(static_cast<double>(played[ParamId::subLevel]), 0.0, 1.0);
            const auto subOct = static_cast<SubOctave>(played.choice(ParamId::subOctave));
            const double subMult = (subOct == SubOctave::down) ? 0.5 : ((subOct == SubOctave::up) ? 2.0 : 1.0);

            const double carrierAmt = currentFusion * fusionDrive * refRms * 1.45 * phraseGate;
            const double carrier =
                carrierAmt > 1.0e-6 ? (carrierAmt * carrierSample(tone, rad, currentInstHz, sampleRate)) : 0.0;
            const double subFund = (currentFusion * subLevel * refRms * 1.60 * phraseGate) * std::sin(subMult * rad);

            // Upper band: shared 23-model studio filter with bidirectional Fusion Sweep + ADAA2 + Character + Width.
            double hiL = 0.0;
            double hiR = 0.0;
            if (filterGate > 0.0) {
                const double baseCut = static_cast<double>(played[ParamId::filterCutoff]);
                const double fusionOct = static_cast<double>(played[ParamId::filterFusion]) * currentFusion * 4.0;
                const double effCut = std::clamp(baseCut * std::exp2(fusionOct), 20.0, 20000.0);
                const auto fModel = filterModelAt(played.choice(ParamId::filterModel));
                filterCoefs.set({fModel, effCut, static_cast<double>(played[ParamId::filterRes]),
                                 static_cast<double>(played[ParamId::filterShape])},
                                filterRate);

                hiL = filterL.process(filterCoefs, snHiL + carrier, -1.0) * filterGate;
                hiR = filterR.process(filterCoefs, snHiR + carrier, +1.0) * filterGate;

                // ADAA2 harmonic glue (zero aliasing) with analytic RMS-preserving drive scaling:
                // smoothly moves from clean transparency (0%) to rich tube saturation (50%) to snarling neuro drive
                // (100%).
                const double satAmt = std::clamp(static_cast<double>(played[ParamId::satDrive]), 0.0, 1.0);
                if (satAmt > 1.0e-4) {
                    const double drv = 1.0 + 6.0 * satAmt + 26.0 * satAmt * satAmt;
                    constexpr double kSatRef = 0.155;
                    const double comp = kSatRef / std::max(std::tanh(kSatRef * drv), 1.0e-6);
                    const double wet = std::min(1.0, satAmt * 5.0);
                    const double sL = satL.process(hiL * drv) * comp;
                    const double sR = satR.process(hiR * drv) * comp;
                    hiL += wet * (sL - hiL);
                    hiR += wet * (sR - hiR);
                } else {
                    (void)satL.process(hiL);
                    (void)satR.process(hiR);
                }

                // Studio Character stage: flat-magnitude allpass dispersion + air sheen.
                const double charAmt = std::clamp(static_cast<double>(played[ParamId::character]), 0.0, 1.0);
                if (charAmt > 1.0e-4) {
                    double dL = hiL, dR = hiR;
                    charDisp.process(dL, dR, hba::dsp::CharacterMode::disperser);
                    charAir.process(dL, dR, hba::dsp::CharacterMode::vintageAir);
                    hiL += charAmt * (dL - hiL);
                    hiR += charAmt * (dR - hiR);
                }

                // Sub-safe stereo width strictly on upper band (> subSplitHz).
                const double width = std::clamp(static_cast<double>(played[ParamId::stereoWidth]), 0.0, 2.0);
                const double midHi = 0.5 * (hiL + hiR);
                const double sideHi = 0.5 * (hiL - hiR) * width;
                hiL = midHi + sideHi;
                hiR = midHi - sideHi;
            }

            // Stereo diffusion space fed by upper ballistic band (rings cleanly across Beat 1 drop!).
            const double spaceMix = std::clamp(static_cast<double>(played[ParamId::spaceMix]), 0.0, 1.0);
            double spL = 0.0;
            double spR = 0.0;
            space.process(hiL, hiR, static_cast<double>(played[ParamId::spaceDecay]),
                          static_cast<double>(played[ParamId::spaceDamp]), spL, spR);

            // Sub band: 100% mono phase-locked anchor when subLock is enabled.
            // Equal-power space blend on upper band (> subSplitHz) so spaceMix opens smoothly
            // from dry rhythmic punch to lush stereo dreamwave/neuro diffusion while sub stays mono.
            // Scrub any low-frequency intermodulation products created by ADAA2/Space below subSplitHz
            // so club sub correlation stays >= 0.999 even at 200% Width + 100% Space.
            const double upperDry = std::cos(spaceMix * 0.40 * kPi);
            const double upperWet = std::sin(spaceMix * 0.50 * kPi) * 1.12;
            double upperL = hiL * upperDry + spL * upperWet;
            double upperR = hiR * upperDry + spR * upperWet;
            double lowL = snLowL;
            double lowR = snLowR;
            if (played.flag(ParamId::subLock)) {
                double imdLoL = 0.0, cleanHiL = 0.0, imdLoR = 0.0, cleanHiR = 0.0;
                postSubSplitL.process(subSplitCoefs, upperL, imdLoL, cleanHiL);
                postSubSplitR.process(subSplitCoefs, upperR, imdLoR, cleanHiR);
                const double mono = 0.5 * (snLowL + snLowR + imdLoL + imdLoR) * (1.0 - 0.65 * currentFusion) + subFund;
                lowL = mono;
                lowR = mono;
                upperL = cleanHiL;
                upperR = cleanHiR;
            } else {
                lowL = snLowL * (1.0 - 0.65 * currentFusion) + subFund;
                lowR = snLowR * (1.0 - 0.65 * currentFusion) + subFund;
            }

            // Track live sub mono correlation for telemetry & truth tests.
            subCorrSumLR += corrAlpha * (lowL * lowR - subCorrSumLR);
            subCorrSumL2 += corrAlpha * (lowL * lowL - subCorrSumL2);
            subCorrSumR2 += corrAlpha * (lowR * lowR - subCorrSumR2);
            const double denom = std::sqrt(std::max(subCorrSumL2 * subCorrSumR2, 1.0e-12));
            lastSubCorr = (subCorrSumL2 + subCorrSumR2 > 1.0e-9) ? std::clamp(subCorrSumLR / denom, -1.0, 1.0) : 1.0;

            // Recombine flat LR4 low + high + space tail with smooth dry ducking.
            const double wetL = lowL + upperL;
            const double wetR = lowR + upperR;

            const double mix = std::clamp(static_cast<double>(played[ParamId::mix]), 0.0, 1.0);
            const double dryDuck = std::clamp(static_cast<double>(played[ParamId::dryDuck]), 0.0, 1.0);
            const double dryGain = 1.0 - mix * dryDuck * phraseGate;

            double outL = inL * dryGain + wetL * mix;
            double outR = inR * dryGain + wetR * mix;

            const double outGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::outputGain]));
            outL *= outGain;
            outR *= outGain;

            // Zero-latency linked C^2 output safety ceiling.
            if (played.flag(ParamId::limit)) {
                const double ceilLin = hba::dsp::dbToGain(static_cast<double>(played[ParamId::ceiling]));
                const double gain = hba::dsp::softClipLinked(outL, outR, 0.85 * ceilLin, ceilLin);
                if (gain < 0.9999) {
                    const double gr = -hba::dsp::gainToDb(std::max(gain, 1.0e-6));
                    blockMaxGrDb = std::max(blockMaxGrDb, gr);
                }
            }

            if (!std::isfinite(outL))
                outL = 0.0;
            if (!std::isfinite(outR))
                outR = 0.0;

            left[i] = static_cast<float>(outL);
            right[i] = static_cast<float>(outR);
            blockMaxOutL = std::max(blockMaxOutL, std::abs(outL));
            blockMaxOutR = std::max(blockMaxOutR, std::abs(outR));
        }

        const double blockDecay = std::pow(meterDecay, static_cast<double>(numSamples));
        inPeakL = std::max(blockMaxInL, inPeakL * blockDecay);
        inPeakR = std::max(blockMaxInR, inPeakR * blockDecay);
        outPeakL = std::max(blockMaxOutL, outPeakL * blockDecay);
        outPeakR = std::max(blockMaxOutR, outPeakR * blockDecay);
        grDb = std::max(blockMaxGrDb, grDb * blockDecay);

        // Publish telemetry snapshot.
        tel.sampleRate = static_cast<float>(sampleRate);
        tel.bpm = static_cast<float>(bpm);
        tel.active = (outPeakL > 1.0e-4 || outPeakR > 1.0e-4 || solver.active() || midiSustaining || phraseGate > 0.01);
        tel.note = activeMidiNote;
        tel.noteHeld = noteHeld;
        tel.phraseActive = solver.active() || midiSustaining;
        tel.phraseProgress =
            solver.active() ? static_cast<float>(static_cast<double>(solver.frame()) /
                                                 static_cast<double>(std::max<std::int64_t>(1, solver.totalFrames())))
                            : (midiSustaining ? 1.0f : 0.0f);
        tel.instHz = static_cast<float>(currentInstHz);
        tel.fusion = static_cast<float>(currentFusion);
        tel.targetHz = static_cast<float>(resolvedTargetHz(smoothTargetNote + static_cast<double>(pitchBendSemitones),
                                                           static_cast<double>(played[ParamId::fineTune])));
        tel.targetHits = solver.targetHits();
        tel.landingErrMs = static_cast<float>(lastLandingErrMs);
        tel.capturedLive = capture.hasLiveHit();
        tel.subCorr = static_cast<float>(lastSubCorr);
        tel.hitWave = useLiveCapture(played) ? capture.wavePreview() : kit.wavePreview(played.choice(ParamId::kitHit));

        tel.envLevel = static_cast<float>(std::clamp(envFollower, 0.0, 1.0));
        tel.duckGain = static_cast<float>(1.0 - static_cast<double>(played[ParamId::dryDuck]) * phraseGate);
        tel.inPeakL = static_cast<float>(inPeakL);
        tel.inPeakR = static_cast<float>(inPeakR);
        tel.outPeakL = static_cast<float>(outPeakL);
        tel.outPeakR = static_cast<float>(outPeakR);
        tel.gainReductionDb = static_cast<float>(grDb);
        for (std::size_t idx = 0; idx < tel.played.size(); ++idx) {
            const auto id = static_cast<ParamId>(idx);
            const auto dest = modDestFor(id);
            const double val = static_cast<double>(played[id]);
            tel.played[idx] = static_cast<float>(dest ? hba::core::displayValue(modDestInfo(*dest), val) : val);
        }
        for (std::size_t s = 0; s < kModSourceCount; ++s)
            tel.source[s] = static_cast<float>(modSources[s]);
        for (std::size_t slot = 0; slot < kModSlotCount; ++slot)
            tel.route[slot] = static_cast<float>(modSends[slot]);
        for (int m = 0; m < kModCount; ++m) {
            const auto idx = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(modCfg, m);
            tel.modTime[idx] = time;
            tel.modPhase[idx] = static_cast<float>(hba::dsp::resolveLanePhase(modCfg, m, tickClock));
            tel.modValue[idx] = static_cast<float>(modSources[static_cast<std::size_t>(modulatorSource(m))]);
            tel.modClock[idx] = time.mode == ModMode::freeRun      ? tickClock.freeSec
                                : time.mode == ModMode::freeRetrig ? tickClock.noteSec
                                : time.mode == ModMode::sync       ? tickClock.hostPpq
                                                                   : tickClock.notePpq;
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize) { impl_->prepare(sampleRate, maxBlockSize); }
void Engine::reset() noexcept RC_NONBLOCKING { impl_->reset(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept RC_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept RC_NONBLOCKING { impl_->curves = curves; }

void Engine::noteOn(int midiNote) noexcept RC_NONBLOCKING {
    const int clamped = std::clamp(midiNote, 0, 127);
    const bool wasEmpty = impl_->noteStack.empty();
    impl_->noteStack.push(clamped);
    impl_->noteHeld = true;
    impl_->noteAgeSec = 0.0;
    impl_->noteAgePpq = 0.0;
    impl_->releaseNotePpq = -1.0;
    ++impl_->noteSeed;
    impl_->activeMidiNote = clamped;
    impl_->midiTargetNote = std::clamp(static_cast<double>(clamped), 24.0, 84.0);
    if (wasEmpty)
        impl_->smoothTargetNote = impl_->midiTargetNote;
    impl_->useMidiTarget = true;
    impl_->midiTriggerPending = true;
}

void Engine::noteOff(int midiNote) noexcept RC_NONBLOCKING {
    impl_->noteStack.remove(std::clamp(midiNote, 0, 127));
    if (impl_->noteStack.empty()) {
        impl_->noteHeld = false;
        impl_->releaseNotePpq = impl_->noteAgePpq;
    } else {
        impl_->activeMidiNote = impl_->noteStack.top();
        impl_->midiTargetNote = std::clamp(static_cast<double>(impl_->activeMidiNote), 24.0, 84.0);
    }
}

void Engine::pitchBend(float semitones) noexcept RC_NONBLOCKING {
    impl_->pitchBendSemitones = std::clamp(semitones, -48.0f, 48.0f);
}
void Engine::setModWheel(float norm01) noexcept RC_NONBLOCKING { impl_->modWheel = std::clamp(norm01, 0.0f, 1.0f); }
void Engine::setTimbre(float norm01) noexcept RC_NONBLOCKING { impl_->timbre = std::clamp(norm01, 0.0f, 1.0f); }
void Engine::setAftertouch(float norm01) noexcept RC_NONBLOCKING { impl_->aftertouch = std::clamp(norm01, 0.0f, 1.0f); }

void Engine::allNotesOff() noexcept RC_NONBLOCKING {
    impl_->noteStack.clear();
    impl_->noteHeld = false;
    impl_->releaseNotePpq = impl_->noteAgePpq;
    impl_->midiSustaining = false;
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept RC_NONBLOCKING {
    impl_->processBlock(params, transport, left, right, numSamples, scLeft, scRight);
}

int Engine::latencySamples() const noexcept RC_NONBLOCKING { return 0; }
double Engine::sampleRate() const noexcept RC_NONBLOCKING { return impl_->sampleRate; }

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    // Account for maximum possible modulated spaceMix/spaceDecay plus a decaying grain or active ballistic phrase.
    double maxSpaceMix = static_cast<double>(params[ParamId::spaceMix]);
    double maxDecayMs = static_cast<double>(params[ParamId::spaceDecay]);
    const auto mixDest = modDestFor(ParamId::spaceMix);
    const auto decDest = modDestFor(ParamId::spaceDecay);
    for (const auto& r : routes) {
        if (r.source == ModSource::off || std::abs(r.amount) < 1.0e-5f)
            continue;
        if (mixDest && r.dest == *mixDest)
            maxSpaceMix = std::clamp(maxSpaceMix + std::abs(static_cast<double>(r.amount)), 0.0, 1.0);
        if (decDest && r.dest == *decDest)
            maxDecayMs =
                std::clamp(maxDecayMs * std::exp2(2.0 * std::abs(static_cast<double>(r.amount))), 60.0, 3600.0);
    }
    const double spaceTail = SpaceStage::tailSecondsFor(maxSpaceMix, maxDecayMs);
    // Add 0.35 s for the longest 260 ms PSOLA grain + filter ring.
    return std::max(0.35, spaceTail + 0.30);
}

const TelemetrySnapshot& Engine::telemetry() const noexcept RC_NONBLOCKING { return impl_->tel; }

} // namespace rc
