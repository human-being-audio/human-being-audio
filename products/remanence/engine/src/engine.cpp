// SPDX-License-Identifier: AGPL-3.0-or-later
#include "rm/engine.h"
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

} // namespace

struct Engine::Impl {
    double sr = 48000.0;
    double dt = 1.0 / 48000.0;
    double lastBpm = 172.0;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    ModConfigs modCfg{};
    hba::dsp::LaneClock tickClock{};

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

    // Physical WDF Jiles-Atherton magnetic tape heads (2 bus + 2 dub loop) with 2x HIIR oversampling
    hba::dsp::wdf::TapeHeadWdf busTapeL{}, busTapeR{};
    hba::dsp::wdf::TapeHeadWdf loopTapeL{}, loopTapeR{};
    hba::dsp::Oversampler busOsL{}, busOsR{}, loopOsL{}, loopOsR{};
    hba::dsp::DelayLine<double> busDryDelayL{}, busDryDelayR{}, busSubDelay{};
    detail::TapeToneStage busTone{};
    detail::TapeToneStage wetTone{};

    // 4-head stereo fractional Hermite tape transport
    detail::HermiteDelayRing ringL{}, ringR{};
    std::array<double, kHeadCount> smHeadMs{187.5, 375.0, 562.5, 750.0};
    std::array<double, kHeadCount> targetHeadMs{187.5, 375.0, 562.5, 750.0};
    std::array<double, kHeadCount> headRms{};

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
    hba::dsp::DcBlocker dcL{}, dcR{};

    // Guardrails: Mono Sub Anchor, pure-wet Transient Shield, Envelope Follower, Look-Ahead Limiter
    hba::dsp::Lr4Split drySubSplitL{}, drySubSplitR{};
    hba::dsp::Lr4Split wetSubSplitL{}, wetSubSplitR{};
    hba::dsp::Lr4Split wetOutSubSplitL{}, wetOutSubSplitR{};
    hba::dsp::TransientSplit transientSplit{};
    double envFollower = 0.0;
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
    double capstanCoef = 0.001;

    double activeHold = 0.0;
    double lastFluxH = 0.0;
    double lastFluxM = 0.0;
    double tapeSatEnv = 0.0;
    double motorSpeed = 1.0;
    double brakeDelayMs = 0.0;
    double brakeAtkCoef = 0.0001;
    double brakeRelCoef = 0.0002;
    double wearNoiseCoef = 0.25;
    double dropoutAtkCoef = 0.08;
    double dropoutRelCoef = 0.004;
    double dropoutStepScale = 1.0;
    double loopOsLat = 4.0;
    double lastCapstanDrift = 0.0;
    TelemetrySnapshot telemetry{};

    static double processTape2x(hba::dsp::Oversampler& os, hba::dsp::wdf::TapeHeadWdf& head, double x, double drive,
                                double bias) noexcept HBA_NONBLOCKING {
        float up[2];
        os.up(static_cast<float>(x), up);
        float out[2];
        out[0] = static_cast<float>(head.process(static_cast<double>(up[0]), drive, bias));
        out[1] = static_cast<float>(head.process(static_cast<double>(up[1]), drive, bias));
        return static_cast<double>(os.down(out));
    }

    void prepare(double sampleRate) {
        sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        dt = 1.0 / sr;
        dcL.prepare(8.0, sr);
        dcR.prepare(8.0, sr);
        smoothFastCoef = hba::dsp::onePoleCoef(0.012, dt);
        rmsCoef = hba::dsp::onePoleCoef(0.040, dt);
        doorStep = 1.0 / std::max(1.0, 0.008 * sr);
        capstanCoef = hba::dsp::onePoleCoef(0.045, dt);
        brakeAtkCoef = hba::dsp::onePoleCoef(0.38, dt);
        brakeRelCoef = hba::dsp::onePoleCoef(0.26, dt);
        wearNoiseCoef = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 3800.0), dt);
        dropoutAtkCoef = hba::dsp::onePoleCoef(0.00026, dt);
        dropoutRelCoef = hba::dsp::onePoleCoef(0.0052, dt);
        dropoutStepScale = 48000.0 / sr;

        busOsL.prepare(2);
        busOsR.prepare(2);
        loopOsL.prepare(2);
        loopOsR.prepare(2);
        const int osLat = busOsL.latencySamples();
        loopOsLat = static_cast<double>(loopOsL.latencySamples());
        busDryDelayL.prepare(osLat);
        busDryDelayR.prepare(osLat);
        busSubDelay.prepare(osLat);

        busTapeL.prepare(sr * 2.0);
        busTapeR.prepare(sr * 2.0);
        loopTapeL.prepare(sr * 2.0);
        loopTapeR.prepare(sr * 2.0);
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

    void reset() noexcept HBA_NONBLOCKING {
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
        freePpq = 0.0;
        noteAgeSeconds = 0.0;
        noteAgeQuarters = 0.0;
        releaseNotePpq = -1.0;
        noteSeed = 1u;
        busTapeL.reset();
        busTapeR.reset();
        loopTapeL.reset();
        loopTapeR.reset();
        busOsL.reset();
        busOsR.reset();
        loopOsL.reset();
        loopOsR.reset();
        busDryDelayL.clear();
        busDryDelayR.clear();
        busSubDelay.clear();
        lastFluxH = 0.0;
        lastFluxM = 0.0;
        lastCapstanDrift = 0.0;
        tapeSatEnv = 0.0;
        motorSpeed = 1.0;
        brakeDelayMs = 0.0;
        busTone.reset();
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
        loopSubSplitL.reset();
        loopSubSplitR.reset();
        drySubSplitL.reset();
        drySubSplitR.reset();
        wetSubSplitL.reset();
        wetSubSplitR.reset();
        wetOutSubSplitL.reset();
        wetOutSubSplitR.reset();
        primed = false;
        energyTank.reset();
        transientSplit.reset();
        limiter.reset();
        dcL.reset();
        dcR.reset();
        envFollower = 0.0;
        smSendGate = 1.0;
        smChokeGate = 1.0;
        activeHold = 0.0;
        controlCountdown = 0;
        sources.fill(0.0);
        sends.fill(0.0);
        for (double& h : headRms)
            h = 0.0;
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
        modCfg = runModulators(baseParams, routes, curves, tickClock, sources, motionVal);

        const ModSums sums = modSums(routes, sources, sends);
        played = playedParams(baseParams, sums);
        for (int m = 0; m < kModCount; ++m) {
            const ParamId speedId = modParam(m, ModField::speed);
            played[speedId] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(played[speedId])));
        }

        // Update formulations & filter coefficients at control rate
        const auto form = wdfFormulation(static_cast<TapeFormulation>(played.choice(ParamId::formulation)));
        busTapeL.setFormulation(form);
        busTapeR.setFormulation(form);
        loopTapeL.setFormulation(form);
        loopTapeR.setFormulation(form);

        const auto spd = static_cast<TapeSpeed>(played.choice(ParamId::speed));
        const double bump = static_cast<double>(played[ParamId::headBump]);
        const double gap = static_cast<double>(played[ParamId::gapLoss]);
        const double wear = static_cast<double>(played[ParamId::wear]);
        const double tiltDb = static_cast<double>(played[ParamId::tilt]);
        wetTone.setParams(spd, bump, gap, wear, tiltDb);
        busTone.copyCoefsFrom(wetTone);

        targetHeadMs = headDelayTimesMs(played, lastBpm);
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

        const double dubCut = std::clamp(static_cast<double>(played[ParamId::dubCutoff]), 120.0, 0.45 * sr);
        const double dubRes = std::clamp(static_cast<double>(played[ParamId::dubRes]), 0.0, 0.90);
        const double dubQ = 0.7071067811865475 + 5.8 * dubRes * dubRes;
        dubLpCoefs = hba::dsp::SvfCoefs::make(dubCut, dubQ, sr);

        const double hpfHz = std::clamp(static_cast<double>(played[ParamId::dubHpf]), 20.0, 1200.0);
        dubHpCoefs = hba::dsp::SvfCoefs::make(hpfHz, 0.7071067811865475, sr);

        const double subHz = std::clamp(static_cast<double>(played[ParamId::subAnchor]), 40.0, 320.0);
        subCoefs = hba::dsp::butterworth(subHz, sr);

        if (static_cast<DubRouting>(played.choice(ParamId::routing)) == DubRouting::kronecker)
            scatter4 = hba::dsp::KroneckerScattering4::make(static_cast<double>(played[ParamId::crossFeed]));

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

void Engine::prepare(double sampleRate, int /*maxBlockSize*/) { impl_->prepare(sampleRate); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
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
    return impl_->limiter.latency() + impl_->busOsL.latencySamples();
}
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sr; }

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    if (params.flag(ParamId::freeze))
        return std::numeric_limits<double>::infinity();

    const auto reach = [&](ParamId id, bool highest) {
        const double base = static_cast<double>(params[id]);
        const auto dest = modDestFor(id);
        if (!dest)
            return base;
        const auto [low, high] = hba::core::modSumBounds(routes, *dest, kModSources);
        return hba::core::applyModulation(modDestInfo(*dest), base, highest ? high : low);
    };

    const double maxFb = std::clamp(reach(ParamId::feedback, true), 0.0, 1.15);
    // Supercritical dub feedback (>= 95% with tape saturation) can self-oscillate indefinitely.
    if (maxFb >= 0.95)
        return std::numeric_limits<double>::infinity();

    const double sr = std::max(impl_->sr, 8000.0);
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
    const double longestTapSec = std::min(kMaxDelayMs - 60.0, baseMs * maxRatio) * 0.001;

    // Geometric decay time to -90 dBFS (accounting for feedback gain per round trip)
    double echoRingSec = longestTapSec;
    if (maxFb > 0.02) {
        const double dbPerPass = -20.0 * std::log10(std::min(maxFb, 0.9499));
        const double passes = std::ceil((90.0 + totalLiftDb) / std::max(dbPerPass, 0.25));
        echoRingSec = longestTapSec * (passes + 1.0);
    }

    const double minSub = std::max(20.0, reach(ParamId::subAnchor, false));
    const double nepers = (90.0 + totalLiftDb) / 20.0 * std::log(10.0);
    const double filterRing =
        (std::sqrt(2.0) / (hba::dsp::kTwoPi * minSub) + 1.0 / (hba::dsp::kTwoPi * 8.0)) * (nepers + 3.0);
    return latencySec + echoRingSec + filterRing + 0.20;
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
        const bool sendGateOn = (midiMode == MidiMode::sendThrow) ? d.noteGate : (!sendThrowParam || d.noteGate);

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
            for (std::size_t h = 0; h < kHeadCount; ++h) {
                d.smHeadLvl[h] = static_cast<double>(p[headLevelParam(static_cast<int>(h))]);
                d.smHeadMs[h] = d.targetHeadMs[h];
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
            d.smHeadMs[h] += d.capstanCoef * (d.targetHeadMs[h] - d.smHeadMs[h]);
            d.smPanL[h] += smoothFast * (d.targetPanL[h] - d.smPanL[h]);
            d.smPanR[h] += smoothFast * (d.targetPanR[h] - d.smPanR[h]);
        }
        d.smInvNorm += smoothFast * (d.targetInvNorm - d.smInvNorm);
        d.smDryG += smoothFast * (d.targetDryG - d.smDryG);
        d.smWetG += smoothFast * (d.targetWetG - d.smWetG);
        d.smInGain += smoothFast * (d.targetInGain - d.smInGain);
        d.smOutGain += smoothFast * (d.targetOutGain - d.smOutGain);
        d.smCeiling += smoothFast * (d.targetCeiling - d.smCeiling);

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
        const double envCoef = keyEnv > d.envFollower ? d.envAttackCoef : d.envReleaseCoef;
        d.envFollower += envCoef * (std::min(keyEnv, 2.0) - d.envFollower);

        // Tape Bus mode: 2x oversampled Jiles-Atherton WDF head with stereo magnetic crosstalk & exact latency
        // alignment
        const double excDrive = tapeExcitationDrive(d.smDrive);
        const double dcBias = d.smBias * 0.45;
        const double xtalk = 0.008 + 0.024 * d.smWear;
        const double alignedDryL = d.busDryDelayL.process(inL);
        const double alignedDryR = d.busDryDelayR.process(inR);
        double dryL = alignedDryL;
        double dryR = alignedDryR;
        if (tapeInDry) {
            if (subLock) {
                double lowL = 0.0, highL = 0.0, lowR = 0.0, highR = 0.0;
                d.drySubSplitL.process(d.subCoefs, inL, lowL, highL);
                d.drySubSplitR.process(d.subCoefs, inR, lowR, highR);
                const double subMono = d.busSubDelay.process(0.5 * (lowL + lowR));
                const double xHiL = highL * (1.0 - xtalk) + highR * xtalk;
                const double xHiR = highR * (1.0 - xtalk) + highL * xtalk;
                double hiL = Engine::Impl::processTape2x(d.busOsL, d.busTapeL, xHiL, excDrive, dcBias);
                double hiR = Engine::Impl::processTape2x(d.busOsR, d.busTapeR, xHiR, excDrive, dcBias * 0.96);
                d.busTone.process(hiL, hiR);
                dryL = subMono + hiL;
                dryR = subMono + hiR;
            } else {
                const double xInL = inL * (1.0 - xtalk) + inR * xtalk;
                const double xInR = inR * (1.0 - xtalk) + inL * xtalk;
                dryL = Engine::Impl::processTape2x(d.busOsL, d.busTapeL, xInL, excDrive, dcBias);
                dryR = Engine::Impl::processTape2x(d.busOsR, d.busTapeR, xInR, excDrive, dcBias * 0.96);
                d.busTone.process(dryL, dryR);
            }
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
        if (subLock) {
            double lowL = 0.0, highL = 0.0, lowR = 0.0, highR = 0.0;
            d.wetSubSplitL.process(d.subCoefs, sendL, lowL, highL);
            d.wetSubSplitR.process(d.subCoefs, sendR, lowR, highR);
            sendL = highL;
            sendR = highR;
        }
        sendL *= sendDoor;
        sendR *= sendDoor;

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

        // Read all 4 fractional Hermite playback heads (compensating loopOsLat for exact 0-drift repeats)
        std::array<double, kHeadCount> hL{}, hR{};
        double tapSumL = 0.0, tapSumR = 0.0;
        for (std::size_t h = 0; h < kHeadCount; ++h) {
            const double dSampL =
                std::max(2.0, (d.smHeadMs[h] + d.brakeDelayMs + driftMsL) * 0.001 * d.sr - d.loopOsLat);
            const double dSampR =
                std::max(2.0, (d.smHeadMs[h] + d.brakeDelayMs + driftMsR) * 0.001 * d.sr - d.loopOsLat);
            hL[h] = d.ringL.read(dSampL) * d.dropoutEnv * motorGain;
            hR[h] = d.ringR.read(dSampR) * d.dropoutEnv * motorGain;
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
            fbInL = hL[0] * (1.0 - 0.35 * d.smCrossFeed) + hR[0] * (0.35 * d.smCrossFeed);
            fbInR = hR[0] * (1.0 - 0.35 * d.smCrossFeed) + hL[0] * (0.35 * d.smCrossFeed);
            break;
        case DubRouting::pingPong: {
            const double x = 0.25 + 0.75 * d.smCrossFeed;
            fbInL = hR[0] * x + hL[0] * (1.0 - x);
            fbInR = hL[0] * x + hR[0] * (1.0 - x);
            break;
        }
        case DubRouting::multiTap:
            fbInL = (hL[0] * 0.45 + hL[1] * 0.30 + hL[2] * 0.15 + hL[3] * 0.10);
            fbInR = (hR[0] * 0.45 + hR[1] * 0.30 + hR[2] * 0.15 + hR[3] * 0.10);
            break;
        case DubRouting::kronecker: {
            // Exact 4x4 orthogonal Kronecker Givens scattering with unity-energy stereo projection!
            std::array<double, 4> vecL = hL;
            std::array<double, 4> vecR = hR;
            d.scatter4.apply(vecL);
            d.scatter4.apply(vecR);
            fbInL = 0.5 * (vecL[0] + vecL[2] + vecR[1] - vecR[3]);
            fbInR = 0.5 * (vecR[0] + vecR[2] + vecL[1] - vecL[3]);
            break;
        }
        }

        // In-loop Dub Filter (SVF LP + Loop HPF + LR4 Sub Anchor protection)
        fbInL = d.dubLpL.lowpass(d.dubLpCoefs, fbInL);
        fbInR = d.dubLpR.lowpass(d.dubLpCoefs, fbInR);
        fbInL = d.dubHpL.highpass(d.dubHpCoefs, fbInL);
        fbInR = d.dubHpR.highpass(d.dubHpCoefs, fbInR);
        if (subLock) {
            double lowL = 0.0, highL = 0.0, lowR = 0.0, highR = 0.0;
            d.loopSubSplitL.process(d.subCoefs, fbInL, lowL, highL);
            d.loopSubSplitR.process(d.subCoefs, fbInR, lowR, highR);
            fbInL = highL;
            fbInR = highR;
        }

        // PassiveEnergyTank keeps supercritical feedback (>100%) and Freeze strictly bounded
        const double tankGain = d.energyTank.regulate(std::array<double, 2>{fbInL, fbInR}, 0.72);
        const double fbGain = (freezeNow ? 1.0 : d.smFeedback) * tankGain * chokeDoor;

        // Write into the magnetic tape head (WDF Jiles-Atherton ferromagnetic hysteresis!)
        double writeL = (freezeNow ? 0.0 : sendL) + fbInL * fbGain;
        double writeR = (freezeNow ? 0.0 : sendR) + fbInR * fbGain;

        // Subtle sample-rate-invariant filtered oxide hiss when Wear > 0
        if (d.smWear > 0.02 && !freezeNow) {
            const double nScale = 0.00045 * d.smWear * d.smWear;
            d.wearNoiseLpL += d.wearNoiseCoef * (d.rng.nextBipolar() * nScale - d.wearNoiseLpL);
            d.wearNoiseLpR += d.wearNoiseCoef * (d.rng.nextBipolar() * nScale - d.wearNoiseLpR);
            writeL += d.wearNoiseLpL;
            writeR += d.wearNoiseLpR;
        }

        const double xWriteL = writeL * (1.0 - xtalk) + writeR * xtalk;
        const double xWriteR = writeR * (1.0 - xtalk) + writeL * xtalk;
        const double magL = Engine::Impl::processTape2x(d.loopOsL, d.loopTapeL, xWriteL, excDrive, dcBias);
        const double magR = Engine::Impl::processTape2x(d.loopOsR, d.loopTapeR, xWriteR, excDrive, dcBias * 0.96);
        d.lastFluxH = tapeInDry ? d.busTapeL.lastH() : d.loopTapeL.lastH();
        d.lastFluxM = tapeInDry ? d.busTapeL.lastM() : d.loopTapeL.lastM();
        const double satAbs = std::min(1.0, std::abs(d.lastFluxM) * 1.15);
        d.tapeSatEnv += (satAbs > d.tapeSatEnv ? rmsCoef * 2.0 : rmsCoef * 0.35) * (satAbs - d.tapeSatEnv);

        // 8 Hz DC blocker inside loop
        const double cleanL = d.dcL.process(magL);
        const double cleanR = d.dcR.process(magR);

        d.ringL.push(cleanL * chokeDoor);
        d.ringR.push(cleanR * chokeDoor);

        // Wet Tone stage (Head Bump + Gap Loss + 1 kHz Tilt) + Sub Anchor output guard + Stereo Width + Ducking
        d.wetTone.process(wetL, wetR);
        if (subLock) {
            double lowL = 0.0, highL = 0.0, lowR = 0.0, highR = 0.0;
            d.wetOutSubSplitL.process(d.subCoefs, wetL, lowL, highL);
            d.wetOutSubSplitR.process(d.subCoefs, wetR, lowR, highR);
            wetL = highL;
            wetR = highR;
        }
        const double mid = 0.5 * (wetL + wetR);
        const double side = 0.5 * (wetL - wetR) * d.smWidth;
        wetL = (mid + side) * chokeDoor;
        wetR = (mid - side) * chokeDoor;

        const double duckGain = 1.0 / (1.0 + 4.5 * d.smDuck * d.envFollower);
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
    for (std::size_t h = 0; h < kHeadCount; ++h)
        t.headLevel[h] = static_cast<float>(std::clamp(d.headRms[h] * 2.5, 0.0, 1.0));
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
