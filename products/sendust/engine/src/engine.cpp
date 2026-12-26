// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rm/engine.h"
#include "space.h"
#include "tape_head.h"
#include "tone_stage.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/random.h>
#include <hba/dsp/scattering.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transient_split.h>
#include <hba/dsp/wdf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace rm {

namespace {
constexpr double kActiveThreshold = 1.0e-4; // -80 dBFS
constexpr double kActiveHoldSeconds = 0.35;

// Loop Shift in semitones, kept in range: a value that is not a number would stay in its smoother, and in the
// loop, for good.
double loopShiftSemitones(float st) noexcept HBA_NONBLOCKING {
    return std::isfinite(st) ? std::clamp(static_cast<double>(st), -12.0, 12.0) : 0.0;
}

} // namespace

struct Engine::Impl {
    double sr = 48000.0;
    double dt = 1.0 / 48000.0;
    double lastBpm = 172.0;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    ModConfigs modCfg{};
    hba::dsp::LaneClock tickClock{};
    hba::core::ModPlayback<Motion> modPlayback{};

    // MIDI expression & playable MIDI Door
    hba::dsp::NoteStack notes{};
    int lastNote = 60;
    bool noteGate = false;
    double targetNote = 60.0;
    double glidedNote = 60.0;
    double bendSemitones = 0.0;
    double wheel = 0.0;
    double slide = 0.0;
    double aftertouch = 0.0;
    double freeSeconds = 0.0;
    double freePpq = 0.0;
    double noteAgeSeconds = 0.0;
    double noteAgeQuarters = 0.0;
    double releaseNotePpq = -1.0;
    std::uint32_t noteSeed = 1u;

    // Physical WDF Jiles-Atherton magnetic tape heads (2 bus + 2 dub loop) with 1x/2x/4x HIIR oversampling
    int osFactor = 2;
    detail::BiasedTapeHead busTapeL{}, busTapeR{};
    detail::BiasedTapeHead loopTapeL{}, loopTapeR{};
    hba::dsp::Oversampler busOsL{}, busOsR{}, loopOsL{}, loopOsR{};
    hba::dsp::DelayLine<double> busDryDelayL{}, busDryDelayR{}, busSubDelay{};
    detail::TapeToneStage busTone{};
    detail::TapeToneStage wetTone{};

    // 4-head stereo fractional Hermite tape transport
    detail::HermiteDelayRing ringL{}, ringR{};
    std::array<double, kHeadCount> smHeadMs{187.5, 375.0, 562.5, 750.0};
    std::array<double, kHeadCount> targetHeadMs{187.5, 375.0, 562.5, 750.0};
    std::array<double, kHeadCount> headRms{};
    std::array<detail::MotorGlide, kHeadCount> motors{};
    std::array<detail::ReverseHead, kHeadCount> reverseHeads{};
    std::array<detail::ReverseHead::Taps, kHeadCount> reverseTaps{};
    double inertiaSec = -1.0;

    // Loop pitch, smear and the spring
    detail::GrainShifter shiftL{}, shiftR{};
    detail::Diffuser smearL{}, smearR{};
    detail::SpringTank springTank{};
    double shiftRatio = 1.0;
    double smShiftBlend = 0.0, smSmear = 0.0, smSpring = 0.0, smThrow = 0.0;
    double reverseRamp = 0.0, reverseStep = 1.0 / 1440.0;
    double busRamp = 0.0, busStep = 1.0 / 480.0; // 0: the dry signal passes by Tape Bus, 1: through it
    double kickReturn = 0.0, kickReturnCoef = 0.999;
    bool kickWasOn = false;
    std::uint32_t kickSeed = 1u;

    // What is on the tape, for the editor
    std::array<float, kTapeHistoryBins> tapeHistory{};
    int tapeHistoryHead = 0;
    int historyBinSamples = 576;
    int historyCount = 0;
    double historyPeak = 0.0;

    // Capstan wow, flutter, scrape-flutter & wear noise
    detail::QuadratureLfo wowL{}, wowR{};
    detail::QuadratureLfo flutL{}, flutR{};
    detail::QuadratureLfo scrapeL{}, scrapeR{};
    hba::dsp::XorShift32 rng{0x524d4e4eu};
    double wearNoiseLpL = 0.0, wearNoiseLpR = 0.0;
    double dropoutEnv = 1.0;

    // In-loop dub SVF lowpass + loop HPF + PassiveEnergyTank + DC blockers
    hba::dsp::SvfCoefs dubLpCoefs{};
    hba::dsp::SvfState dubLpL{}, dubLpR{};
    hba::dsp::SvfCoefs dubHpCoefs{};
    hba::dsp::SvfState dubHpL{}, dubHpR{};
    hba::dsp::SvfCoefs subCoefs{};
    hba::dsp::Lr4Split loopSubSplitL{}, loopSubSplitR{};
    hba::dsp::PassiveEnergyTank energyTank{};
    hba::dsp::KroneckerScattering4 scatter4{};
    // 1 / the gain of the Kronecker loop's strongest mode (rm/tape.h), so the strongest mode returns at exactly
    // Feedback: read from the table for heads at their pattern's spacing, bounded for heads pressed off it.
    const KroneckerGains* kronGains = &kroneckerGains();
    double kronNorm = 1.0, smKronNorm = 1.0;
    hba::dsp::DcBlocker dcL{}, dcR{};

    // Guardrails: Mono Sub Anchor, pure-wet Transient Shield, Envelope Follower, Look-Ahead Limiter
    hba::dsp::Lr4Split drySubSplitL{}, drySubSplitR{};
    hba::dsp::Lr4Split wetSubSplitL{}, wetSubSplitR{};
    hba::dsp::Lr4Split wetOutSubSplitL{}, wetOutSubSplitR{};
    double subLockRamp = 1.0, subLockMix = 1.0; // how much of the anchored sound plays: a switch between the two clicks
    hba::dsp::TransientSplit transientSplit{};
    // Env stops at 1. What Duck hears goes on past it, so a louder input ducks further.
    double envFollower = 0.0, duckFollower = 0.0;
    hba::dsp::Limiter limiter{};

    // Control-rate smoothed parameters & cached gains
    int controlCountdown = 0;
    bool primed = false;
    Params played = Params::defaults();
    ModSourceValues sources{};
    Matrix::Sends sends{};

    double smDrive = 0.38;
    double smBias = 0.0;
    double smWow = 0.18;
    double smFlutter = 0.12;
    double smFeedback = 0.48;
    double smCrossFeed = 0.35;
    double smWear = 0.15;
    double smWidth = 1.15;
    double smDuck = 0.20;
    double smShield = 0.25;
    std::array<double, kHeadCount> smHeadLvl{0.85, 0.65, 0.45, 0.30};
    std::array<double, kHeadCount> smPanL{0.7071, 0.7071, 0.7071, 0.7071};
    std::array<double, kHeadCount> smPanR{0.7071, 0.7071, 0.7071, 0.7071};
    std::array<double, kHeadCount> targetPanL{0.7071, 0.7071, 0.7071, 0.7071};
    std::array<double, kHeadCount> targetPanR{0.7071, 0.7071, 0.7071, 0.7071};
    double smInvNorm = 1.0, targetInvNorm = 1.0;
    double smoothFastCoef = 0.002, rmsCoef = 0.0005;
    double smDryG = 0.84, smWetG = 0.54;
    double targetDryG = 0.84, targetWetG = 0.54;
    double smInGain = 1.0, smOutGain = 1.0, smCeiling = 0.944;
    double targetInGain = 1.0, targetOutGain = 1.0, targetCeiling = 0.944;
    double envSensGain = 1.0;
    double envAttackCoef = 0.01, envReleaseCoef = 0.001;
    double doorStep = 1.0 / 384.0;
    double smSendGate = 1.0;
    double smChokeGate = 1.0;
    double freezeHold = 0.0; // 0: repeats return at Feedback, 1: at exactly what they were

    // What the filters, the spring and the loop's matrix are drawn from at each control tick. A step in one would
    // click, so each glides, frequencies and times by ratio, and lands on its value.
    struct Drawn {
        double bump = 0.0, gap = 0.0, wear = 0.0, tiltDb = 0.0, dubRes = 0.0, crossFeed = 0.0;
        double dubHz = 1000.0, dubHpfHz = 100.0, subHz = 100.0, springT60 = 1.0;
    } drawn{};
    double drawnCoef = 1.0;

    void glideDrawn() noexcept HBA_NONBLOCKING {
        const auto value = [this](ParamId id) { return static_cast<double>(played[id]); };
        const auto by = [this](double& now, double to) {
            now = primed && std::abs(to - now) > 1.0e-6 ? now + drawnCoef * (to - now) : to;
        };
        const auto byRatio = [this](double& now, double to) {
            now = primed && std::abs(to / now - 1.0) > 1.0e-6 ? now * std::pow(to / now, drawnCoef) : to;
        };
        by(drawn.bump, value(ParamId::headBump));
        by(drawn.gap, value(ParamId::gapLoss));
        by(drawn.wear, value(ParamId::wear));
        by(drawn.tiltDb, value(ParamId::tilt));
        by(drawn.dubRes, value(ParamId::dubRes));
        by(drawn.crossFeed, value(ParamId::crossFeed));
        byRatio(drawn.dubHz, std::clamp(value(ParamId::dubCutoff), 120.0, 0.45 * sr));
        byRatio(drawn.dubHpfHz, std::clamp(value(ParamId::dubHpf), 20.0, 1200.0));
        byRatio(drawn.subHz, std::clamp(value(ParamId::subAnchor), 40.0, 320.0));
        byRatio(drawn.springT60, value(ParamId::springDecay) * 0.001);
    }

    double activeHold = 0.0;
    double lastFluxH = 0.0;
    double lastFluxM = 0.0;
    double tapeSatEnv = 0.0;
    double motorSpeed = 1.0;
    double brakeDelayMs = 0.0;
    double brakeAtkCoef = 0.0001;
    double brakeRelCoef = 0.0002;
    double wearNoiseCoef = 0.25;
    double wearNoiseLevel = 0.00045;
    double dropoutAtkCoef = 0.08;
    double dropoutRelCoef = 0.004;
    double dropoutStepScale = 1.0;
    double loopOsLat = 4.0;
    double lastCapstanDrift = 0.0;
    TelemetrySnapshot telemetry{};

    static double processTape(hba::dsp::Oversampler& os, int factor, detail::BiasedTapeHead& head, double x,
                              double drive, double bias) noexcept HBA_NONBLOCKING {
        if (factor <= 1)
            return head.process(x, drive, bias);
        float up[4]{};
        os.up(static_cast<float>(x), up);
        float out[4]{};
        for (int k = 0; k < factor; ++k)
            out[k] = static_cast<float>(head.process(static_cast<double>(up[k]), drive, bias));
        return static_cast<double>(os.down(out));
    }

    void prepare(double sampleRate, int oversamplingFactor = 2) {
        sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        dt = 1.0 / sr;
        osFactor =
            (oversamplingFactor == 1 || oversamplingFactor == 2 || oversamplingFactor == 4) ? oversamplingFactor : 2;
        dcL.prepare(8.0, sr);
        dcR.prepare(8.0, sr);
        smoothFastCoef = hba::dsp::onePoleCoef(0.012, dt);
        drawnCoef = hba::dsp::onePoleCoef(0.012, dt * kControlInterval);
        rmsCoef = hba::dsp::onePoleCoef(0.040, dt);
        doorStep = 1.0 / std::max(1.0, 0.008 * sr);
        reverseStep = 1.0 / std::max(1.0, 0.03 * sr);
        busStep = 1.0 / std::max(1.0, 0.01 * sr);
        historyBinSamples = std::max(1, static_cast<int>(std::lround(kTapeHistoryBinMs * 0.001 * sr)));
        shiftL.prepare(sr);
        shiftR.prepare(sr);
        smearL.prepare(sr, kSmearStageMsL);
        smearR.prepare(sr, kSmearStageMsR);
        springTank.prepare(sr);
        inertiaSec = -1.0;
        brakeAtkCoef = hba::dsp::onePoleCoef(0.38, dt);
        brakeRelCoef = hba::dsp::onePoleCoef(0.26, dt);
        wearNoiseCoef = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 3800.0), dt);
        wearNoiseLevel = 0.00045 * hba::dsp::noiseRateScale(sr);
        dropoutAtkCoef = hba::dsp::onePoleCoef(0.00026, dt);
        dropoutRelCoef = hba::dsp::onePoleCoef(0.0052, dt);
        dropoutStepScale = 48000.0 / sr;

        const int osPrep = osFactor > 1 ? osFactor : 2;
        busOsL.prepare(osPrep);
        busOsR.prepare(osPrep);
        loopOsL.prepare(osPrep);
        loopOsR.prepare(osPrep);
        const int osLat = osFactor > 1 ? busOsL.latencySamples() : 0;
        loopOsLat = osFactor > 1 ? static_cast<double>(loopOsL.latencySamples()) : 0.0;
        busDryDelayL.prepare(osLat);
        busDryDelayR.prepare(osLat);
        busSubDelay.prepare(osLat);

        const double tapeSr = sr * static_cast<double>(osFactor);
        busTapeL.prepare(tapeSr);
        busTapeR.prepare(tapeSr);
        loopTapeL.prepare(tapeSr);
        loopTapeR.prepare(tapeSr);
        busTone.prepare(sr);
        wetTone.prepare(sr);

        const auto maxDelaySamples = static_cast<std::size_t>(std::ceil(kMaxDelayMs * 0.001 * sr)) + 256u;
        ringL.prepare(maxDelaySamples);
        ringR.prepare(maxDelaySamples);

        wowL.setRate(0.47, sr);
        wowR.setRate(0.53, sr);
        flutL.setRate(6.8, sr);
        flutR.setRate(7.9, sr);
        scrapeL.setRate(15.3, sr);
        scrapeR.setRate(17.7, sr);

        energyTank.prepare(sr);
        transientSplit.prepare(sr);
        limiter.prepare(sr);
        reset();
    }

    void clearBus() noexcept HBA_NONBLOCKING {
        busTapeL.reset();
        busTapeR.reset();
        busOsL.reset();
        busOsR.reset();
        busSubDelay.clear();
        busTone.reset();
        drySubSplitL.reset();
        drySubSplitR.reset();
    }

    void clearSubLock() noexcept HBA_NONBLOCKING {
        busSubDelay.clear();
        for (auto* split : {&drySubSplitL, &drySubSplitR, &wetSubSplitL, &wetSubSplitR, &loopSubSplitL, &loopSubSplitR,
                            &wetOutSubSplitL, &wetOutSubSplitR})
            split->reset();
    }

    // What stays above the Sub Anchor, crossed over with the whole sound while the lock turns.
    void anchor(hba::dsp::Lr4Split& splitL, hba::dsp::Lr4Split& splitR, double& l, double& r) noexcept HBA_NONBLOCKING {
        if (subLockMix <= 0.0)
            return;
        double lowL = 0.0, highL = 0.0, lowR = 0.0, highR = 0.0;
        splitL.process(subCoefs, l, lowL, highL);
        splitR.process(subCoefs, r, lowR, highR);
        l = (1.0 - subLockMix) * l + subLockMix * highL;
        r = (1.0 - subLockMix) * r + subLockMix * highR;
    }

    // What the tape holds of its input: the heads, loop, spring, filters, limiter and followers.
    void clearAudio() noexcept HBA_NONBLOCKING {
        clearBus();
        loopTapeL.reset();
        loopTapeR.reset();
        loopOsL.reset();
        loopOsR.reset();
        busDryDelayL.clear();
        busDryDelayR.clear();
        lastFluxH = 0.0;
        lastFluxM = 0.0;
        lastCapstanDrift = 0.0;
        tapeSatEnv = 0.0;
        motorSpeed = 1.0;
        brakeDelayMs = 0.0;
        wetTone.reset();
        ringL.reset();
        ringR.reset();
        wowL.reset(0.0);
        wowR.reset(1.1);
        flutL.reset(0.4);
        flutR.reset(2.3);
        scrapeL.reset(0.7);
        scrapeR.reset(1.9);
        wearNoiseLpL = wearNoiseLpR = 0.0;
        dropoutEnv = 1.0;
        dubLpL.reset();
        dubLpR.reset();
        dubHpL.reset();
        dubHpR.reset();
        clearSubLock();
        primed = false;
        energyTank.reset();
        transientSplit.reset();
        limiter.reset();
        dcL.reset();
        dcR.reset();
        envFollower = duckFollower = 0.0;
        smSendGate = 1.0;
        smChokeGate = 1.0;
        activeHold = 0.0;
        controlCountdown = 0;
        for (double& h : headRms)
            h = 0.0;
        for (auto& r : reverseHeads)
            r.grains.phase = 0.0;
        shiftL.reset();
        shiftR.reset();
        smearL.reset();
        smearR.reset();
        springTank.reset();
        smShiftBlend = smSmear = smSpring = smThrow = 0.0;
        reverseRamp = 0.0;
        kickReturn = 0.0;
        for (auto& x : tapeHistory)
            x = 0.0f;
        tapeHistoryHead = 0;
        historyCount = 0;
        historyPeak = 0.0;
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        kickWasOn = false;
        notes.clear();
        lastNote = 60;
        noteGate = false;
        targetNote = 60.0;
        glidedNote = 60.0;
        bendSemitones = 0.0;
        wheel = 0.0;
        slide = 0.0;
        aftertouch = 0.0;
        freeSeconds = 0.0;
        modPlayback = {};
        freePpq = 0.0;
        noteAgeSeconds = 0.0;
        noteAgeQuarters = 0.0;
        releaseNotePpq = -1.0;
        noteSeed = 1u;
        for (auto& x : sources)
            x = 0.0;
        for (auto& x : sends)
            x = 0.0;
        kickSeed = noteSeed;
        telemetry = TelemetrySnapshot{};
        telemetry.sampleRate = static_cast<float>(sr);
    }

    void updateControl(const Params& baseParams) noexcept HBA_NONBLOCKING {
        // Key glide
        const double glideSec = static_cast<double>(baseParams[ParamId::glide]) * 0.001;
        if (glideSec <= 1.0e-5) {
            glidedNote = targetNote;
        } else {
            const double alpha = 1.0 - std::exp(-kFollowerTimeConstants * (dt * kControlInterval) / glideSec);
            glidedNote += alpha * (targetNote - glidedNote);
        }

        // Motion modulators (shared hba::core::runModulators)
        tickClock.freeSec = freeSeconds;
        tickClock.noteSec = noteAgeSeconds;
        tickClock.hostPpq = freePpq;
        tickClock.notePpq = noteAgeQuarters;
        tickClock.releasePpq = noteGate ? -1.0 : releaseNotePpq;
        tickClock.seed = noteSeed;

        sources[static_cast<std::size_t>(ModSource::off)] = 0.0;
        sources[static_cast<std::size_t>(ModSource::env)] = std::clamp(envFollower, 0.0, 1.0);
        sources[static_cast<std::size_t>(ModSource::key)] = std::clamp((glidedNote - 60.0) / 48.0, -1.0, 1.0);
        sources[static_cast<std::size_t>(ModSource::bend)] = std::clamp(bendSemitones / 2.0, -1.0, 1.0);
        sources[static_cast<std::size_t>(ModSource::wheel)] = wheel;
        sources[static_cast<std::size_t>(ModSource::slide)] = slide;
        sources[static_cast<std::size_t>(ModSource::pressure)] = aftertouch;
        for (int k = 0; k < kMacroCount; ++k)
            sources[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(baseParams[macroParam(k)]);

        double motionVal = 1.0;
        modCfg = runModulators(baseParams, routes, curves, tickClock, sources, motionVal, modPlayback);

        const ModSums sums = modSums(routes, sources, sends);
        played = playedParams(baseParams, sums);
        for (int m = 0; m < kModCount; ++m) {
            const ParamId speedId = modParam(m, ModField::speed);
            played[speedId] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(played[speedId])));
        }

        // Update formulations & filter coefficients at control rate
        const auto form = static_cast<TapeFormulation>(played.choice(ParamId::formulation));
        busTapeL.setFormulation(form);
        busTapeR.setFormulation(form);
        loopTapeL.setFormulation(form);
        loopTapeR.setFormulation(form);

        glideDrawn();
        const auto spd = static_cast<TapeSpeed>(played.choice(ParamId::speed));
        wetTone.setParams(spd, drawn.bump, drawn.gap, drawn.wear, drawn.tiltDb);
        busTone.copyCoefsFrom(wetTone);

        targetHeadMs = headDelayTimesMs(played, lastBpm);
        const double inertia = static_cast<double>(played[ParamId::inertia]) * 0.001;
        if (inertia != inertiaSec) {
            inertiaSec = inertia;
            for (auto& m : motors)
                m.setSettle(inertia, dt);
        }
        for (std::size_t h = 0; h < kHeadCount; ++h)
            motors[h].setTarget(targetHeadMs[h]);
        shiftRatio = std::exp2(loopShiftSemitones(played[ParamId::shift]) / 12.0);
        springTank.setDecay(drawn.springT60);
        kickReturnCoef = std::exp(-std::log(1000.0) * dt / std::max(drawn.springT60, 0.05));
        const double widthScale = std::min(static_cast<double>(played[ParamId::width]), 1.5);
        double levelNorm = 0.0;
        for (std::size_t h = 0; h < kHeadCount; ++h) {
            const double pan = std::clamp(kHeadBasePans[h] * widthScale, -1.0, 1.0);
            targetPanL[h] = std::sqrt(0.5 * (1.0 - pan));
            targetPanR[h] = std::sqrt(0.5 * (1.0 + pan));
            const double lvl = static_cast<double>(played[headLevelParam(static_cast<int>(h))]);
            levelNorm += lvl * lvl;
        }
        targetInvNorm = levelNorm > 0.25 ? (1.0 / std::sqrt(levelNorm)) : 1.0;

        dubLpCoefs = hba::dsp::SvfCoefs::make(drawn.dubHz, dubFilterQ(drawn.dubRes), sr);
        dubHpCoefs = hba::dsp::SvfCoefs::make(drawn.dubHpfHz, 0.7071067811865475, sr);
        subCoefs = hba::dsp::butterworth(drawn.subHz, sr);

        if (static_cast<DubRouting>(played.choice(ParamId::routing)) == DubRouting::kronecker) {
            const double cf = static_cast<double>(played[ParamId::crossFeed]);
            const int pattern = played.choice(ParamId::headPattern);
            scatter4 = hba::dsp::KroneckerScattering4::make(drawn.crossFeed);
            const auto pat = static_cast<HeadPattern>(pattern);
            kronNorm = 1.0 / (loopPressed(DubRouting::kronecker, pat, targetHeadMs) ? kroneckerBoundMode(cf).gain
                                                                                    : kronGains->at(cf, pat));
        }

        const auto [dg, wg] = mixGains(static_cast<double>(played[ParamId::mix]));
        targetDryG = dg;
        targetWetG = wg;
        targetInGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::inputGain]));
        targetOutGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::outputGain]));
        targetCeiling = hba::dsp::dbToGain(static_cast<double>(played[ParamId::ceiling]));
        envSensGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::envSens]));
        envAttackCoef = hba::dsp::onePoleCoef(static_cast<double>(played[ParamId::envAttack]) * 0.001, dt);
        envReleaseCoef = hba::dsp::onePoleCoef(static_cast<double>(played[ParamId::envRelease]) * 0.001, dt);
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int /*maxBlockSize*/, int oversamplingFactor) {
    impl_->prepare(sampleRate, oversamplingFactor);
}
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }

void Engine::noteOn(int midiNote) noexcept HBA_NONBLOCKING {
    const int n = std::clamp(midiNote, 0, 127);
    impl_->notes.push(n);
    impl_->lastNote = n;
    impl_->targetNote = static_cast<double>(n);
    if (!impl_->noteGate)
        impl_->glidedNote = impl_->targetNote;
    impl_->noteGate = true;
    impl_->noteAgeSeconds = 0.0;
    impl_->noteAgeQuarters = 0.0;
    impl_->releaseNotePpq = -1.0;
    ++impl_->noteSeed;
}

void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING {
    impl_->notes.remove(std::clamp(midiNote, 0, 127));
    if (!impl_->notes.empty()) {
        impl_->lastNote = impl_->notes.top();
        impl_->targetNote = static_cast<double>(impl_->lastNote);
    } else if (impl_->noteGate) {
        impl_->noteGate = false;
        impl_->releaseNotePpq = impl_->noteAgeQuarters;
    }
}

void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING {
    impl_->bendSemitones = std::isfinite(semitones) ? static_cast<double>(semitones) : 0.0;
}
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->wheel = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}
void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->slide = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01) * 2.0 - 1.0, -1.0, 1.0) : 0.0;
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->aftertouch = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}
void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    impl_->notes.clear();
    if (impl_->noteGate) {
        impl_->noteGate = false;
        impl_->releaseNotePpq = impl_->noteAgeQuarters;
    }
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    return impl_->limiter.latency() + (impl_->osFactor > 1 ? impl_->busOsL.latencySamples() : 0);
}
int Engine::oversamplingFactor() const noexcept HBA_NONBLOCKING { return impl_->osFactor; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sr; }

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    // MIDI Mode Freeze holds the loop for as long as a key is down, which the host cannot know ahead.
    if (params.flag(ParamId::freeze) || static_cast<MidiMode>(params.choice(ParamId::midiMode)) == MidiMode::freeze)
        return std::numeric_limits<double>::infinity();

    const auto reach = [&](ParamId id, bool highest) {
        const double base = static_cast<double>(params[id]);
        const auto dest = modDestFor(id);
        if (!dest)
            return base;
        const auto [low, high] = hba::core::modSumBounds(routes, *dest, kModSources);
        return hba::core::applyModulation(modDestInfo(*dest), base, highest ? high : low);
    };

    const double sr = std::max(impl_->sr, 8000.0);
    const double maxSpring = std::clamp(reach(ParamId::spring, true), 0.0, 1.0);
    // Every routing's strongest mode returns at Feedback times the dub filter's peak, which is highest at the
    // most resonance and with the cutoff furthest above the Loop HPF. At and above 95% the saturated loop can hold
    // forever.
    const double maxFb = std::clamp(reach(ParamId::feedback, true), 0.0, 1.15);
    const double maxLoop = maxFb * dubPeakGain(reach(ParamId::dubCutoff, true), reach(ParamId::dubRes, true),
                                               reach(ParamId::dubHpf, false), false, 0.0, sr);
    if (maxLoop >= 0.95)
        return std::numeric_limits<double>::infinity();
    const auto door = static_cast<MidiMode>(params.choice(ParamId::midiMode));
    const bool springRings = maxSpring > 0.0 || params.flag(ParamId::kick) || door == MidiMode::kick;
    // Spring Decay is the mids' T60; the lows circulate slower and ring past it, and -90 dB is half as far again.
    const double springSec = springRings ? 2.0 * std::max(reach(ParamId::springDecay, true), 300.0) * 0.001 : 0.0;
    const bool reverses = params.flag(ParamId::reverse) || door == MidiMode::reverse;
    const double slowest = std::exp2(std::clamp(reach(ParamId::varispeed, false), -12.0, 12.0) / 12.0);

    const double latencySec = static_cast<double>(latencySamples()) / sr;
    const double maxInDb = std::max(0.0, reach(ParamId::inputGain, true));
    const double maxOutDb = std::max(0.0, reach(ParamId::outputGain, true));
    const double maxTiltDb =
        0.5 * std::max(std::abs(reach(ParamId::tilt, true)), std::abs(reach(ParamId::tilt, false)));
    const double maxBumpDb = headBumpGainDb(reach(ParamId::headBump, true));
    const double totalLiftDb = maxInDb + maxOutDb + maxTiltDb + maxBumpDb + 12.0;

    // Worst-case longest active head time (ms -> s)
    double baseMs = params.flag(ParamId::headSync) ? 2000.0 : reach(ParamId::head1Time, true);
    const auto& ratios = headRatios(static_cast<HeadPattern>(params.choice(ParamId::headPattern)));
    double maxRatio = ratios[0];
    for (std::size_t i = 1; i < kHeadCount; ++i)
        maxRatio = std::max(maxRatio, ratios[i]);
    // A pass takes the longest head's time (twice it reversed) and the slowest band's time through the smear.
    const double longestTapSec = std::min(kHeadMaxMs, baseMs * maxRatio / slowest) * 0.001 * (reverses ? 2.0 : 1.0) +
                                 smearSlowestDelayMs(reach(ParamId::smear, true)) * 0.001;

    // Geometric decay time to -90 dBFS (accounting for feedback gain per round trip)
    double echoRingSec = longestTapSec;
    if (maxLoop > 0.02) {
        const double dbPerPass = -20.0 * std::log10(std::min(maxLoop, 0.9499));
        const double passes = std::ceil((90.0 + totalLiftDb) / std::max(dbPerPass, 0.25));
        echoRingSec = longestTapSec * (passes + 1.0);
    }

    const double minSub = std::max(20.0, reach(ParamId::subAnchor, false));
    const double nepers = (90.0 + totalLiftDb) / 20.0 * std::log(10.0);
    const double filterRing =
        (std::sqrt(2.0) / (hba::dsp::kTwoPi * minSub) + 1.0 / (hba::dsp::kTwoPi * 8.0)) * (nepers + 3.0);
    return latencySec + echoRingSec + springSec + filterRing + 0.20;
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    hba::dsp::ScopedFlushDenormals flushDenormals;
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    auto& d = *impl_;
    const double dt = d.dt;
    const double smoothFast = d.smoothFastCoef;
    const double rmsCoef = d.rmsCoef;

    d.lastBpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, 20.0, 400.0) : 172.0;
    const double qStep = d.lastBpm / 60.0 * dt;

    const bool subLock = params.flag(ParamId::subLock);
    const bool tapeInDry = params.flag(ParamId::tapeInDry);
    const bool limitOn = params.flag(ParamId::limit);
    const auto routing = static_cast<DubRouting>(params.choice(ParamId::routing));
    const auto midiMode = static_cast<MidiMode>(params.choice(ParamId::midiMode));
    const bool freezeParam = params.flag(ParamId::freeze);
    const bool brakeParam = params.flag(ParamId::brake);
    const bool sendThrowParam = params.flag(ParamId::sendThrow);
    const bool reverseParam = params.flag(ParamId::reverse);
    const bool throwParam = params.flag(ParamId::dubThrow);
    const bool kickParam = params.flag(ParamId::kick);
    const bool sendGated = midiMode == MidiMode::sendThrow || sendThrowParam;

    // The spring is knocked as Kick turns on, or by each note with the MIDI Door on Spring Kick.
    bool kickNow = kickParam && !d.kickWasOn;
    d.kickWasOn = kickParam;
    if (d.noteSeed != d.kickSeed) {
        kickNow = kickNow || midiMode == MidiMode::kick;
        d.kickSeed = d.noteSeed;
    }
    if (kickNow) {
        d.springTank.kick(0.6);
        d.kickReturn = 1.0;
    }
    const double startTapMs = d.smHeadMs[0] + d.brakeDelayMs;
    double springPeak = 0.0;
    const bool useSc =
        (static_cast<EnvSource>(params.choice(ParamId::envSource)) == EnvSource::sidechain) && scLeft != nullptr;
    const float* const scR = scRight != nullptr ? scRight : scLeft;

    double inPeakL = 0.0, inPeakR = 0.0, outPeakL = 0.0, outPeakR = 0.0;
    double minLimGain = 1.0;
    double lastDuckGain = 1.0;

    for (int i = 0; i < numSamples; ++i) {
        if (transport.playing)
            d.freePpq = transport.ppq + qStep * static_cast<double>(i);

        if (d.controlCountdown <= 0) {
            d.updateControl(params);
            d.controlCountdown = kControlInterval;
        }
        --d.controlCountdown;

        d.freeSeconds += dt;
        if (!transport.playing)
            d.freePpq += qStep;
        d.noteAgeSeconds += dt;
        d.noteAgeQuarters += qStep;

        const Params& p = d.played;
        const bool freezeNow = freezeParam || (midiMode == MidiMode::freeze && d.noteGate);
        const bool chokeNow = (midiMode == MidiMode::choke && d.noteGate);
        const bool brakeNow = brakeParam || (midiMode == MidiMode::brake && d.noteGate);
        const bool sendGateOn = sendGated ? (d.noteGate || throwParam) : true;
        const bool reverseNow = reverseParam || (midiMode == MidiMode::reverse && d.noteGate);

        // Inertial capstan motor brake: spins down smoothly to 0 RPM while held, and immediately
        // begins relaxing brakeDelayMs back to 0 on release without hanging or overshooting.
        const double targetMotor = brakeNow ? 0.0 : 1.0;
        const double mCoef = brakeNow ? d.brakeAtkCoef : d.brakeRelCoef;
        d.motorSpeed += mCoef * (targetMotor - d.motorSpeed);
        if (brakeNow) {
            const double maxHead =
                std::max(std::max(d.smHeadMs[0], d.smHeadMs[1]), std::max(d.smHeadMs[2], d.smHeadMs[3]));
            const double maxBrake = std::max(0.0, (kMaxDelayMs - 120.0) - maxHead);
            d.brakeDelayMs = std::min(std::min(750.0, maxBrake), d.brakeDelayMs + (1.0 - d.motorSpeed) * dt * 1000.0);
        } else {
            d.brakeDelayMs += d.brakeRelCoef * (0.0 - d.brakeDelayMs);
        }
        const double motorGain = std::clamp(d.motorSpeed * 1.4, 0.0, 1.0);

        if (!d.primed) {
            d.primed = true;
            // Frozen from the start holds nothing, so nothing may slip in as the send closes.
            d.smSendGate = sendGateOn && !freezeNow ? 1.0 : 0.0;
            d.smChokeGate = chokeNow ? 0.0 : 1.0;
            d.freezeHold = freezeNow ? 1.0 : 0.0;
            d.busRamp = tapeInDry ? 1.0 : 0.0;
            d.subLockRamp = subLock ? 1.0 : 0.0;
            d.smDrive = static_cast<double>(p[ParamId::drive]);
            d.smBias = static_cast<double>(p[ParamId::bias]);
            d.smWow = static_cast<double>(p[ParamId::wow]);
            d.smFlutter = static_cast<double>(p[ParamId::flutter]);
            d.smFeedback = static_cast<double>(p[ParamId::feedback]);
            d.smCrossFeed = static_cast<double>(p[ParamId::crossFeed]);
            d.smWear = static_cast<double>(p[ParamId::wear]);
            d.smWidth = static_cast<double>(p[ParamId::width]);
            d.smDuck = static_cast<double>(p[ParamId::duck]);
            d.smShield = static_cast<double>(p[ParamId::shield]);
            d.smKronNorm = d.kronNorm;
            d.smSmear = static_cast<double>(p[ParamId::smear]);
            d.smearL.settle(d.smSmear);
            d.smearR.settle(d.smSmear);
            d.smSpring = static_cast<double>(p[ParamId::spring]);
            for (std::size_t h = 0; h < kHeadCount; ++h) {
                d.smHeadLvl[h] = static_cast<double>(p[headLevelParam(static_cast<int>(h))]);
                d.smHeadMs[h] = d.targetHeadMs[h];
                d.motors[h].snap(d.targetHeadMs[h]);
                d.smPanL[h] = d.targetPanL[h];
                d.smPanR[h] = d.targetPanR[h];
            }
            d.smInvNorm = d.targetInvNorm;
            d.smDryG = d.targetDryG;
            d.smWetG = d.targetWetG;
            d.smInGain = d.targetInGain;
            d.smOutGain = d.targetOutGain;
            d.smCeiling = d.targetCeiling;
        }

        // Smooth continuous parameters
        d.smDrive += smoothFast * (static_cast<double>(p[ParamId::drive]) - d.smDrive);
        d.smBias += smoothFast * (static_cast<double>(p[ParamId::bias]) - d.smBias);
        d.smWow += smoothFast * (static_cast<double>(p[ParamId::wow]) - d.smWow);
        d.smFlutter += smoothFast * (static_cast<double>(p[ParamId::flutter]) - d.smFlutter);
        d.smFeedback += smoothFast * (static_cast<double>(p[ParamId::feedback]) - d.smFeedback);
        d.smCrossFeed += smoothFast * (static_cast<double>(p[ParamId::crossFeed]) - d.smCrossFeed);
        d.smWear += smoothFast * (static_cast<double>(p[ParamId::wear]) - d.smWear);
        d.smWidth += smoothFast * (static_cast<double>(p[ParamId::width]) - d.smWidth);
        d.smDuck += smoothFast * (static_cast<double>(p[ParamId::duck]) - d.smDuck);
        d.smShield += smoothFast * (static_cast<double>(p[ParamId::shield]) - d.smShield);
        for (std::size_t h = 0; h < kHeadCount; ++h) {
            d.smHeadLvl[h] +=
                smoothFast * (static_cast<double>(p[headLevelParam(static_cast<int>(h))]) - d.smHeadLvl[h]);
            d.smHeadMs[h] = d.motors[h].next();
            d.smPanL[h] += smoothFast * (d.targetPanL[h] - d.smPanL[h]);
            d.smPanR[h] += smoothFast * (d.targetPanR[h] - d.smPanR[h]);
        }
        d.smInvNorm += smoothFast * (d.targetInvNorm - d.smInvNorm);
        d.smDryG += smoothFast * (d.targetDryG - d.smDryG);
        d.smWetG += smoothFast * (d.targetWetG - d.smWetG);
        d.smInGain += smoothFast * (d.targetInGain - d.smInGain);
        d.smOutGain += smoothFast * (d.targetOutGain - d.smOutGain);
        d.smCeiling += smoothFast * (d.targetCeiling - d.smCeiling);
        d.smShiftBlend +=
            smoothFast * (std::min(std::abs(loopShiftSemitones(p[ParamId::shift])) / 0.25, 1.0) - d.smShiftBlend);
        d.smSmear += smoothFast * (static_cast<double>(p[ParamId::smear]) - d.smSmear);
        d.smKronNorm += smoothFast * (d.kronNorm - d.smKronNorm);
        d.smSpring += smoothFast * (static_cast<double>(p[ParamId::spring]) - d.smSpring);
        d.smThrow += smoothFast * ((throwParam && !sendGated ? 1.0 : 0.0) - d.smThrow);
        d.reverseRamp =
            reverseNow ? std::min(1.0, d.reverseRamp + d.reverseStep) : std::max(0.0, d.reverseRamp - d.reverseStep);
        d.kickReturn *= d.kickReturnCoef;
        if (subLock && d.subLockRamp <= 0.0)
            d.clearSubLock();
        d.subLockRamp = subLock ? std::min(1.0, d.subLockRamp + d.busStep) : std::max(0.0, d.subLockRamp - d.busStep);
        d.subLockMix = d.subLockRamp * d.subLockRamp * (3.0 - 2.0 * d.subLockRamp);

        // Raised-cosine Send Throw & Choke doors
        if (sendGateOn && !freezeNow)
            d.smSendGate = std::min(1.0, d.smSendGate + d.doorStep);
        else
            d.smSendGate = std::max(0.0, d.smSendGate - d.doorStep);
        const double sendDoor = d.smSendGate * d.smSendGate * (3.0 - 2.0 * d.smSendGate);

        if (chokeNow)
            d.smChokeGate = std::max(0.0, d.smChokeGate - d.doorStep);
        else
            d.smChokeGate = std::min(1.0, d.smChokeGate + d.doorStep);
        const double chokeDoor = d.smChokeGate * d.smChokeGate * (3.0 - 2.0 * d.smChokeGate);

        d.freezeHold = freezeNow ? std::min(1.0, d.freezeHold + d.doorStep) : std::max(0.0, d.freezeHold - d.doorStep);
        const double hold = d.freezeHold * d.freezeHold * (3.0 - 2.0 * d.freezeHold);

        // Input conditioning
        const double rawL = std::isfinite(left[i]) ? static_cast<double>(left[i]) : 0.0;
        const double rawR = std::isfinite(right[i]) ? static_cast<double>(right[i]) : 0.0;
        const double inL = rawL * d.smInGain;
        const double inR = rawR * d.smInGain;
        inPeakL = std::max(inPeakL, std::abs(inL));
        inPeakR = std::max(inPeakR, std::abs(inR));

        // Envelope follower (Input or Sidechain)
        const double keyL = useSc ? (std::isfinite(scLeft[i]) ? static_cast<double>(scLeft[i]) : 0.0) : inL;
        const double keyR = useSc ? (std::isfinite(scR[i]) ? static_cast<double>(scR[i]) : 0.0) : inR;
        const double keyEnv = std::max(std::abs(keyL), std::abs(keyR)) * d.envSensGain;
        const auto follow = [&d](double& level, double target) noexcept HBA_NONBLOCKING {
            level += (target > level ? d.envAttackCoef : d.envReleaseCoef) * (target - level);
        };
        follow(d.envFollower, std::min(keyEnv, 1.0));
        follow(d.duckFollower, std::min(keyEnv, 2.0));

        // Tape Bus mode: 2x oversampled Jiles-Atherton WDF head with stereo magnetic crosstalk & exact latency
        // alignment
        const double excDrive = tapeExcitationDrive(d.smDrive);
        const double dcBias = biasField(d.smBias);
        const double xtalk = 0.008 + 0.024 * d.smWear;
        const double alignedDryL = d.busDryDelayL.process(inL);
        const double alignedDryR = d.busDryDelayR.process(inR);
        double dryL = alignedDryL;
        double dryR = alignedDryR;
        // Turning Tape Bus on or off crosses over between the two, and the tape starts with nothing on it.
        if (tapeInDry && d.busRamp <= 0.0)
            d.clearBus();
        d.busRamp = tapeInDry ? std::min(1.0, d.busRamp + d.busStep) : std::max(0.0, d.busRamp - d.busStep);
        if (d.busRamp > 0.0) {
            // With the lock on, the tape gets what is above the anchor and the lows pass it in mono.
            double tapeInL = inL, tapeInR = inR;
            double subMono = 0.0;
            if (d.subLockMix > 0.0) {
                double lowL = 0.0, highL = 0.0, lowR = 0.0, highR = 0.0;
                d.drySubSplitL.process(d.subCoefs, inL, lowL, highL);
                d.drySubSplitR.process(d.subCoefs, inR, lowR, highR);
                tapeInL = (1.0 - d.subLockMix) * inL + d.subLockMix * highL;
                tapeInR = (1.0 - d.subLockMix) * inR + d.subLockMix * highR;
                subMono = d.busSubDelay.process(d.subLockMix * 0.5 * (lowL + lowR));
            }
            const double xInL = tapeInL * (1.0 - xtalk) + tapeInR * xtalk;
            const double xInR = tapeInR * (1.0 - xtalk) + tapeInL * xtalk;
            double busL = Engine::Impl::processTape(d.busOsL, d.osFactor, d.busTapeL, xInL, excDrive, dcBias);
            double busR = Engine::Impl::processTape(d.busOsR, d.osFactor, d.busTapeR, xInR, excDrive, dcBias * 0.96);
            d.busTone.process(busL, busR);
            busL += subMono;
            busR += subMono;
            const double busMix = d.busRamp * d.busRamp * (3.0 - 2.0 * d.busRamp);
            dryL = (1.0 - busMix) * alignedDryL + busMix * busL;
            dryR = (1.0 - busMix) * alignedDryR + busMix * busR;
        }

        // Pure-wet Transient Shield & LR4 Sub Anchor before echo send.
        // Feed from alignedDryL/R (+loopOsLat) while subtracting loopOsLat from the ring read so both the
        // first echo and every subsequent feedback repeat land sample-accurately on the DAW grid.
        double sendL = alignedDryL;
        double sendR = alignedDryR;
        if (d.smShield > 1.0e-4) {
            double transL = 0.0, transR = 0.0, bodyL = 0.0, bodyR = 0.0;
            d.transientSplit.process(alignedDryL, alignedDryR, d.smShield, 0.55, transL, transR, bodyL, bodyR);
            const double keep = 1.0 - 0.85 * d.smShield;
            sendL = bodyL + transL * keep;
            sendR = bodyR + transR * keep;
        }
        d.anchor(d.wetSubSplitL, d.wetSubSplitR, sendL, sendR);
        sendL *= sendDoor * (1.0 + d.smThrow);
        sendR *= sendDoor * (1.0 + d.smThrow);

        // Capstan wow + flutter + scrape-flutter modulation (ms)
        const double wowModL = d.wowL.next() * d.smWow * 4.2;
        const double wowModR = d.wowR.next() * d.smWow * 4.2;
        const double flutModL = (d.flutL.next() * 0.72 + d.scrapeL.next() * 0.28) * d.smFlutter * 0.85;
        const double flutModR = (d.flutR.next() * 0.72 + d.scrapeR.next() * 0.28) * d.smFlutter * 0.85;
        const double driftMsL = wowModL + flutModL;
        const double driftMsR = wowModR + flutModR + 0.08 * d.smWear; // subtle L/R azimuth skew
        d.lastCapstanDrift = 0.5 * (driftMsL + driftMsR) / 5.0;

        // Sample-rate-invariant oxide wear dropout micro-envelope
        if (d.smWear > 0.05) {
            const double r = d.rng.nextBipolar();
            const double thresh = 1.0 - (0.004 + 0.008 * d.smWear) * d.dropoutStepScale;
            const double targetDrop = (r > thresh) ? (1.0 - 0.35 * d.smWear) : 1.0;
            const double dropCoef = targetDrop < d.dropoutEnv ? d.dropoutAtkCoef : d.dropoutRelCoef;
            d.dropoutEnv += dropCoef * (targetDrop - d.dropoutEnv);
        } else {
            d.dropoutEnv += d.dropoutRelCoef * (1.0 - d.dropoutEnv);
        }

        // Read all 4 fractional Hermite playback heads (compensating loopOsLat for exact 0-drift repeats), forwards,
        // backwards over each head's own time, or crossfaded between. The smear stages and the loop's pitch
        // shifter delay what they pass by a fixed least, so the feedback reads that much earlier and the repeats
        // stay on the grid.
        const double revMix = d.reverseRamp * d.reverseRamp * (3.0 - 2.0 * d.reverseRamp);
        const bool anyFwd = revMix < 1.0;
        const bool anyRev = revMix > 0.0;
        const double fbComp = detail::Diffuser::baseDelaySamples() + d.smShiftBlend * d.shiftL.meanDelaySamples();
        const double msToSamp = 0.001 * d.sr;
        std::array<double, kHeadCount> hL{}, hR{}, fL{}, fR{};
        double tapSumL = 0.0, tapSumR = 0.0;
        for (std::size_t h = 0; h < kHeadCount; ++h) {
            const double offL = (d.brakeDelayMs + driftMsL) * msToSamp - d.loopOsLat;
            const double offR = (d.brakeDelayMs + driftMsR) * msToSamp - d.loopOsLat;
            const auto readBoth = [&](double early, double& outL, double& outR) {
                double l = 0.0, r = 0.0;
                if (anyFwd) {
                    const double headSamp = d.smHeadMs[h] * msToSamp - early;
                    l = (1.0 - revMix) * d.ringL.read(std::max(2.0, headSamp + offL));
                    r = (1.0 - revMix) * d.ringR.read(std::max(2.0, headSamp + offR));
                }
                if (anyRev) {
                    const auto& g = d.reverseTaps[h];
                    l += revMix * (g.gainA * d.ringL.read(std::max(2.0, g.delayA + offL - early)) +
                                   g.gainB * d.ringL.read(std::max(2.0, g.delayB + offL - early)));
                    r += revMix * (g.gainA * d.ringR.read(std::max(2.0, g.delayA + offR - early)) +
                                   g.gainB * d.ringR.read(std::max(2.0, g.delayB + offR - early)));
                }
                const double gain = d.dropoutEnv * motorGain;
                outL = l * gain;
                outR = r * gain;
            };
            if (anyRev)
                d.reverseTaps[h] = d.reverseHeads[h].advance(std::min(d.smHeadMs[h], kReverseMaxWindowMs) * msToSamp);
            readBoth(0.0, hL[h], hR[h]);
            readBoth(fbComp, fL[h], fR[h]);
            const double lvl = d.smHeadLvl[h];
            tapSumL += hL[h] * (lvl * d.smPanL[h]);
            tapSumR += hR[h] * (lvl * d.smPanR[h]);
            const double hMag = std::max(std::abs(hL[h]), std::abs(hR[h])) * lvl;
            d.headRms[h] += rmsCoef * (hMag - d.headRms[h]);
        }
        double wetL = tapSumL * d.smInvNorm * 1.15;
        double wetR = tapSumR * d.smInvNorm * 1.15;

        // Dub feedback matrix across the 4 topologies
        double fbInL = 0.0, fbInR = 0.0;
        switch (routing) {
        case DubRouting::single:
            fbInL = fL[0] * (1.0 - 0.35 * d.smCrossFeed) + fR[0] * (0.35 * d.smCrossFeed);
            fbInR = fR[0] * (1.0 - 0.35 * d.smCrossFeed) + fL[0] * (0.35 * d.smCrossFeed);
            break;
        case DubRouting::pingPong: {
            const double x = 0.25 + 0.75 * d.smCrossFeed;
            fbInL = fR[0] * x + fL[0] * (1.0 - x);
            fbInR = fL[0] * x + fR[0] * (1.0 - x);
            break;
        }
        case DubRouting::multiTap:
            fbInL = (fL[0] * 0.45 + fL[1] * 0.30 + fL[2] * 0.15 + fL[3] * 0.10);
            fbInR = (fR[0] * 0.45 + fR[1] * 0.30 + fR[2] * 0.15 + fR[3] * 0.10);
            break;
        case DubRouting::kronecker: {
            // An orthogonal 4x4 Givens scattering of the heads, projected to stereo; the heads add coherently, so
            // the loop is divided by its strongest mode's gain.
            std::array<double, 4> vecL = fL;
            std::array<double, 4> vecR = fR;
            d.scatter4.apply(vecL);
            d.scatter4.apply(vecR);
            const double g = 0.5 * d.smKronNorm;
            fbInL = g * (vecL[0] + vecL[2] + vecR[1] - vecR[3]);
            fbInR = g * (vecR[0] + vecR[2] + vecL[1] - vecL[3]);
            break;
        }
        }

        // In-loop Dub Filter (SVF LP + Loop HPF + LR4 Sub Anchor protection)
        fbInL = d.dubLpL.lowpass(d.dubLpCoefs, fbInL);
        fbInR = d.dubLpR.lowpass(d.dubLpCoefs, fbInR);
        fbInL = d.dubHpL.highpass(d.dubHpCoefs, fbInL);
        fbInR = d.dubHpR.highpass(d.dubHpCoefs, fbInR);
        d.anchor(d.loopSubSplitL, d.loopSubSplitR, fbInL, fbInR);

        // Smear blurs each repeat toward a wash; Loop Shift pitches it. Both always run so turning them up never
        // releases a stale tail.
        fbInL = d.smearL.process(fbInL, d.smSmear);
        fbInR = d.smearR.process(fbInR, d.smSmear);
        const double shiftedL = d.shiftL.process(fbInL, d.shiftRatio);
        const double shiftedR = d.shiftR.process(fbInR, d.shiftRatio);
        fbInL += d.smShiftBlend * (shiftedL - fbInL);
        fbInR += d.smShiftBlend * (shiftedR - fbInR);

        // The spring hears the echoes and returns beside them, outside the tape loop as on a Space Echo: its
        // resonances peak far above unity, and inside the loop they would grow. A kick opens its return until the
        // crash has rung out, whatever Spring is set to.
        double springL = 0.0, springR = 0.0;
        d.springTank.process(wetL, wetR, springL, springR);
        const double springReturn = std::max(d.smSpring, d.kickReturn);
        springPeak = std::max(springPeak, std::max(std::abs(springL), std::abs(springR)) * springReturn);
        wetL += springL * springReturn * 1.2;
        wetR += springR * springReturn * 1.2;

        // PassiveEnergyTank keeps supercritical feedback (>100%) and Freeze strictly bounded
        const double tankGain = d.energyTank.regulate(std::array<double, 2>{fbInL, fbInR}, 0.72);
        const double fbGain = ((1.0 - hold) * d.smFeedback + hold) * tankGain * chokeDoor;

        // Write into the magnetic tape head (WDF Jiles-Atherton ferromagnetic hysteresis!)
        double writeL = sendL + fbInL * fbGain;
        double writeR = sendR + fbInR * fbGain;

        // Subtle sample-rate-invariant filtered oxide hiss when Wear > 0
        if (d.smWear > 0.02 && !freezeNow) {
            const double nScale = d.wearNoiseLevel * d.smWear * d.smWear;
            d.wearNoiseLpL += d.wearNoiseCoef * (d.rng.nextBipolar() * nScale - d.wearNoiseLpL);
            d.wearNoiseLpR += d.wearNoiseCoef * (d.rng.nextBipolar() * nScale - d.wearNoiseLpR);
            writeL += d.wearNoiseLpL;
            writeR += d.wearNoiseLpR;
        }

        const double xWriteL = writeL * (1.0 - xtalk) + writeR * xtalk;
        const double xWriteR = writeR * (1.0 - xtalk) + writeL * xtalk;
        const double magL = Engine::Impl::processTape(d.loopOsL, d.osFactor, d.loopTapeL, xWriteL, excDrive, dcBias);
        const double magR =
            Engine::Impl::processTape(d.loopOsR, d.osFactor, d.loopTapeR, xWriteR, excDrive, dcBias * 0.96);
        d.lastFluxH = tapeInDry ? d.busTapeL.lastH() : d.loopTapeL.lastH();
        d.lastFluxM = tapeInDry ? d.busTapeL.lastM() : d.loopTapeL.lastM();
        const double satAbs = std::min(1.0, std::abs(d.lastFluxM) * 1.15);
        d.tapeSatEnv += (satAbs > d.tapeSatEnv ? rmsCoef * 2.0 : rmsCoef * 0.35) * (satAbs - d.tapeSatEnv);

        // 8 Hz DC blocker inside loop
        const double cleanL = d.dcL.process(magL);
        const double cleanR = d.dcR.process(magR);

        d.ringL.push(cleanL * chokeDoor);
        d.ringR.push(cleanR * chokeDoor);
        d.historyPeak = std::max(d.historyPeak, std::max(std::abs(cleanL), std::abs(cleanR)) * chokeDoor);
        if (++d.historyCount >= d.historyBinSamples) {
            d.tapeHistory[static_cast<std::size_t>(d.tapeHistoryHead)] =
                static_cast<float>(std::min(d.historyPeak, 4.0));
            d.tapeHistoryHead = (d.tapeHistoryHead + 1) % kTapeHistoryBins;
            d.historyCount = 0;
            d.historyPeak = 0.0;
        }

        // Wet Tone stage (Head Bump + Gap Loss + 1 kHz Tilt) + Sub Anchor output guard + Stereo Width + Ducking
        d.wetTone.process(wetL, wetR);
        d.anchor(d.wetOutSubSplitL, d.wetOutSubSplitR, wetL, wetR);
        const double mid = 0.5 * (wetL + wetR);
        const double side = 0.5 * (wetL - wetR) * d.smWidth;
        wetL = (mid + side) * chokeDoor;
        wetR = (mid - side) * chokeDoor;

        const double duckGain = 1.0 / (1.0 + 4.5 * d.smDuck * d.duckFollower);
        lastDuckGain = duckGain;
        wetL *= duckGain;
        wetR *= duckGain;

        // Equal-power Dry/Wet mix & Output gain
        double outL = (dryL * d.smDryG + wetL * d.smWetG) * d.smOutGain;
        double outR = (dryR * d.smDryG + wetR * d.smWetG) * d.smOutGain;

        // Look-ahead peak limiter (always runs delay line so latency stays sample-aligned)
        d.limiter.process(outL, outR, d.smCeiling, limitOn ? 1.0 : 0.0);
        if (limitOn)
            minLimGain = std::min(minLimGain, d.limiter.gain());

        left[i] = static_cast<float>(outL);
        right[i] = static_cast<float>(outR);
        outPeakL = std::max(outPeakL, std::abs(outL));
        outPeakR = std::max(outPeakR, std::abs(outR));
    }

    // Avoid MSVC STL initializer_list std::max({...}) in nonblocking paths
    const double blockMax = std::max(std::max(inPeakL, inPeakR), std::max(outPeakL, outPeakR));
    const double blockSec = static_cast<double>(numSamples) * dt;
    if (blockMax > kActiveThreshold)
        d.activeHold = kActiveHoldSeconds;
    else
        d.activeHold = std::max(0.0, d.activeHold - blockSec);

    auto& t = d.telemetry;
    t.sampleRate = static_cast<float>(d.sr);
    t.bpm = static_cast<float>(d.lastBpm);
    t.active = d.activeHold > 0.0;
    t.note = d.lastNote;
    t.noteHeld = d.noteGate;
    t.envLevel = static_cast<float>(d.envFollower);
    t.duckGain = static_cast<float>(lastDuckGain);
    t.tapeFluxH = static_cast<float>(d.lastFluxH);
    t.tapeFluxM = static_cast<float>(d.lastFluxM);
    t.tapeSatLevel = static_cast<float>(std::clamp(d.tapeSatEnv, 0.0, 1.0));
    t.motorSpeed = static_cast<float>(std::clamp(d.motorSpeed, 0.0, 1.0));
    t.capstanDrift = static_cast<float>(d.lastCapstanDrift);
    t.tankGain = static_cast<float>(d.energyTank.gain());
    for (std::size_t h = 0; h < kHeadCount; ++h) {
        t.headLevel[h] = static_cast<float>(std::clamp(d.headRms[h] * 2.5, 0.0, 1.0));
        t.headMs[h] = static_cast<float>(d.smHeadMs[h] + d.brakeDelayMs);
    }
    const double ratio0 = headRatios(static_cast<HeadPattern>(d.played.choice(ParamId::headPattern)))[0];
    const double endTapMs = d.smHeadMs[0] + d.brakeDelayMs;
    t.tapeMs = static_cast<float>(endTapMs / ratio0);
    // The read head's speed against the tape over this block is 1 - d(delay)/dt: its pitch in semitones.
    const double slope = (endTapMs - startTapMs) * 0.001 / std::max(blockSec, 1.0e-9);
    t.tapePitch = static_cast<float>(12.0 * std::log2(std::clamp(1.0 - slope, 1.0 / 64.0, 64.0)));
    t.reverseMix = static_cast<float>(d.reverseRamp);
    t.springLevel = static_cast<float>(springPeak);
    t.tapeHistory = d.tapeHistory;
    t.tapeHistoryHead = d.tapeHistoryHead;
    t.inPeakL = static_cast<float>(inPeakL);
    t.inPeakR = static_cast<float>(inPeakR);
    t.outPeakL = static_cast<float>(outPeakL);
    t.outPeakR = static_cast<float>(outPeakR);
    t.gainReductionDb = minLimGain < 0.9999 ? static_cast<float>(-hba::dsp::gainToDb(minLimGain)) : 0.0f;

    for (std::size_t idx = 0; idx < t.played.size(); ++idx) {
        const auto id = static_cast<ParamId>(idx);
        const auto dest = modDestFor(id);
        const double value = static_cast<double>(d.played[id]);
        t.played[idx] = static_cast<float>(dest ? hba::core::displayValue(modDestInfo(*dest), value) : value);
    }
    for (std::size_t s = 0; s < kModSourceCount; ++s)
        t.source[s] = static_cast<float>(d.sources[s]);
    for (std::size_t slot = 0; slot < kModSlotCount; ++slot)
        t.route[slot] = static_cast<float>(d.sends[slot]);
    for (int m = 0; m < kModCount; ++m) {
        const auto idx = static_cast<std::size_t>(m);
        const auto time = hba::dsp::resolveLaneTime(d.modCfg, m);
        t.modTime[idx] = time;
        t.modPhase[idx] = static_cast<float>(hba::dsp::resolveLanePhase(d.modCfg, m, d.tickClock));
        t.modValue[idx] = static_cast<float>(d.sources[static_cast<std::size_t>(modulatorSource(m))]);
        t.modClock[idx] = time.mode == ModMode::freeRun      ? d.tickClock.freeSec
                          : time.mode == ModMode::freeRetrig ? d.tickClock.noteSec
                          : time.mode == ModMode::sync       ? d.tickClock.hostPpq
                                                             : d.tickClock.notePpq;
    }
}

} // namespace rm
