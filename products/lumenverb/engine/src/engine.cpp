// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ap/engine.h"
#include "tone_stage.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/scattering.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transient_split.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace ap {

namespace {
constexpr double kActiveThreshold = 1.0e-4; // -80 dBFS
constexpr double kActiveHoldSeconds = 0.35;
constexpr double kVelvetToFdn = 0.25; // How much of the velvet window also feeds the FDN.

// Precomputed active DVN pulse sorted by delay offset for streaming L2 cache locality.
// Aligned, as the sort that orders them moves each whole at every control tick a sweep lasts.
struct alignas(16) ActivePulse {
    std::size_t d0 = 0;
    std::size_t w0 = 1;
    double invScaleW = internal::BoxcarDelayBuffer::kInvScale;
    double normTime = 0.0;
    double widthScale = 1.0;
    double gMonoL = 0.0;
    double gMonoR = 0.0;
    double gSide = 0.0;
};
} // namespace

struct Engine::Impl {
    double sr = 48000.0;
    double dt = 1.0 / 48000.0;
    int controlCountdown = 0;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    ModSourceValues sources{};
    Matrix::Sends sends{};

    // MIDI state
    hba::dsp::HeldKeys notes{};
    int lastNote = -1;
    double targetNote = kKeyRootMidi;
    double glidedNote = kKeyRootMidi;
    double bendSemitones = 0.0;
    double wheel = 0.0;
    double slide = 0.0;
    double aftertouch = 0.0;
    bool noteGate = false;
    double freePpq = 0.0;
    double noteAgeQuarters = 0.0;
    double noteAgeSeconds = 0.0;
    double freeSeconds = 0.0;
    double releaseNotePpq = -1.0;
    std::uint32_t noteSeed = 0;
    hba::dsp::LaneClock tickClock{};
    hba::core::ModPlayback<Motion> modPlayback{};

    // Input/sidechain guardrails & follower
    std::array<hba::dsp::Lr4Split, 2> subSplit{};
    double subLockRamp = 1.0; // how much of the split sound plays: a switch between the two clicks
    double switchStep = 1.0 / 480.0;
    hba::dsp::TransientSplit transientSplit{};
    double envFollower = 0.0;

    // Pre-delay
    std::array<internal::CubicDelayLine, 2> preDelay{};

    // Chamber 1: Playable Non-Exponential Dark Velvet Noise (DVN) + 2-stage stereo micro-diffuser
    std::array<internal::BoxcarDelayBuffer, 2> dvnRing{};
    std::array<std::array<internal::SchroederAllpass, 2>, 2> dvnDiffuser{};
    std::array<ActivePulse, kDvnPulseCount> activePulses{};
    std::size_t activePulseCount = 0;
    bool dvnSweeping = false;
    std::array<double, kDvnPulseCount> pulsePresence{}; // how much of each pulse plays
    std::size_t pulsesPresent = 0;                      // none plays from here on
    double pulsesDensity = -1.0;                        // the Density they are moving to, below 0 before the first
    bool pulsesGliding = false;
    double pulseCoef = 0.014;

    // Chamber 2: 8x8 Kronecker Nonlinear Shimmer & Doppler FDN
    std::array<internal::CubicDelayLine, kFdnLines> fdnDelay{};
    std::array<double, kFdnLines> smLineBaseMs = kFdnBaseMs;
    std::array<internal::JotShelfState, kFdnLines> fdnShelf{};
    std::array<JotShelfCoefs, kFdnLines> fdnShelfCoefs{};
    std::array<double, kFdnLines> fdnChokeDrain{};
    std::array<double, kFdnLines> fdnDcIn{};
    std::array<double, kFdnLines> fdnDcOut{};
    // Trig-free quadrature oscillators for chorus modulation across the 8 FDN lines.
    std::array<double, kFdnLines> lfoCos{};
    std::array<double, kFdnLines> lfoSin{};
    double lfoStepCos = 1.0;
    double lfoStepSin = 0.0;
    std::array<internal::DualHannPitchShifter, 2> shimmerShift{};
    std::array<hba::dsp::SvfState, 2> shimmerLp{};
    std::size_t dvnStereoOffset = 2u;
    hba::dsp::PassiveEnergyTank energyTank{};
    double shimmerLpHz = 11500.0;
    hba::dsp::SvfCoefs shimmerLpC{};

    // Wet Tone & Output Limiter
    internal::ToneStage tone{};
    hba::dsp::Limiter limiter{};

    // Smoothed audio-rate parameters
    double smDvnLength = 480.0;
    double smShape = 0.0;
    double smDarkness = 0.35;
    double smPreDelayMs = 14.0;
    double smGDvn = 0.70710678;
    double smGFdn = 0.70710678;
    double smSize = 1.0;
    double smPrevSize = 1.0;
    double smDecay = 2400.0;
    double smDecayTilt = 0.0;
    double smDiffusion = 0.78;
    double smModDepth = 0.0;
    double smShimmer = 0.0;
    double smShimmerSpread = 0.35;
    double smDrive = 0.12;
    double smLowCut = 120.0;
    double smHighCut = 9500.0;
    double smTilt = 0.0;
    double smWidth = 1.0;
    double smShield = 0.25;
    double smDuck = 0.0;
    double smDryG = 0.827;
    double smWetG = 0.562;
    double smInGain = 1.0;
    double smOutGain = 1.0;
    double smCeiling = 0.944;
    double smChokeGate = 1.0; // 1 = open, 0 = shut
    double thaw = 1.0;        // 1 = fed and decaying, 0 = held by Freeze
    bool smoothReady = false;

    // Cached sample-rate constants (computed in prepare)
    double smoothFast = 0.0017;
    double smoothSlow = 0.0006;
    double rmsCoef = 0.0008;
    double dcCoef = 0.9976;
    double geomCoef = 0.0047;

    // Cached control-rate coefficients (updated every kControlInterval = 8 samples when inputs change)
    hba::dsp::SvfCoefs subCoefs{};
    hba::dsp::KroneckerScattering8 scatter{};
    double envAtkCoef = 0.01;
    double envRelCoef = 0.001;
    double sizeCoef = 0.001;
    double doorStep = 0.001;
    double sensGain = 1.0;
    double targetDvnLenMs = 480.0;
    double targetPreDelayMs = 14.0;
    double targetGDvn = 0.70710678;
    double targetGFdn = 0.70710678;
    double targetDryG = 0.827;
    double targetWetG = 0.562;
    double targetInGain = 1.0;
    double targetOutGain = 1.0;
    double targetCeiling = 0.944;
    double shimRatioL = 2.0;
    double shimRatioR = 2.0;

    // Dirty-check state for control-rate coefficient builders
    bool dvnValid = false;
    double lastDvnShape = 0.0, lastDvnLen = 0.0, lastDvnDarkness = 0.0;
    bool subCoefsValid = false;
    double lastSubLowCut = 0.0;
    bool toneValid = false;
    double lastToneLowCut = 0.0, lastToneHighCut = 0.0, lastToneTilt = 0.0;
    bool scatterValid = false;
    double lastScatterDiff = 0.0;
    bool ctrlCoefsValid = false;
    double lastEnvAtk = 0.0, lastEnvRel = 0.0, lastEnvSens = 0.0, lastDoppler = 0.0, lastModRate = 0.0;
    bool shimValid = false;
    ShimmerShift lastShiftMode = ShimmerShift::octUp;
    double lastShimSpread = 0.0;
    bool fdnCoefsValid = false;
    double lastFdnSize = 0.0, lastFdnDecay = 0.0, lastFdnDecayTilt = 0.0;
    bool fdnChokeValid = false;
    double lastChokeSize = 0.0, lastChokeDoorSec = 0.0;

    // Activity & RMS monitors (mean-square tracked per sample, sqrt once per block)
    double activeHold = 0.0;
    double dvnMeanSq = 0.0;
    double fdnMeanSq = 0.0;
    double dvnRms = 0.0;
    double fdnRms = 0.0;
    double wallVel = 0.0;

    Params played = Params::defaults();
    ModConfigs modCfg{};
    double motionPlayed = 1.0;
    double lastBpm = 172.0;
    double lastPpq = 0.0;
    TelemetrySnapshot telemetry{};

    void prepare(double sampleRate) {
        sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        dt = 1.0 / sr;
        smoothFast = hba::dsp::onePoleCoef(0.012, dt);
        switchStep = 1.0 / std::max(1.0, 0.01 * sr);
        smoothSlow = hba::dsp::onePoleCoef(0.035, dt);
        rmsCoef = hba::dsp::onePoleCoef(0.025, dt);
        dcCoef = std::exp(-hba::dsp::kTwoPi * 18.0 * dt);
        geomCoef = hba::dsp::onePoleCoef(0.035, dt * static_cast<double>(kControlInterval));
        pulseCoef = hba::dsp::onePoleCoef(0.012, dt * static_cast<double>(kControlInterval));
        transientSplit.prepare(sr);
        // Pre-delay up to 260 ms
        for (auto& d : preDelay)
            d.prepare(static_cast<std::size_t>(std::ceil(0.28 * sr)) + 32u);
        // DVN ring holds up to 2.05 s + max boxcar width + safety margin
        const auto dvnNeeded = static_cast<std::size_t>(std::ceil(2.15 * sr)) + 256u;
        for (auto& b : dvnRing)
            b.prepare(dvnNeeded);
        dvnDiffuser[0][0].prepare(2.71, sr);
        dvnDiffuser[0][1].prepare(4.63, sr);
        dvnDiffuser[1][0].prepare(3.17, sr);
        dvnDiffuser[1][1].prepare(5.21, sr);
        // Allocate FDN lines for Cathedral (longest geometry) x 3.15 + chorus margin (zero realloc on geometry switch).
        const auto& longest = fdnGeometryMs(FdnGeometry::cathedral);
        for (std::size_t i = 0; i < kFdnLines; ++i) {
            const double maxSec = (longest[i] * 0.001) * 3.15 + 0.015;
            fdnDelay[i].prepare(static_cast<std::size_t>(std::ceil(maxSec * sr)) + 32u);
        }
        // Mutually prime Hann windows + quadrature initial phase offset for decorrelated stereo shimmer.
        dvnStereoOffset = std::max<std::size_t>(1u, static_cast<std::size_t>(std::llround(sr / 24000.0)));
        shimmerShift[0].prepare(sr, 64.0, 0.0);
        shimmerShift[1].prepare(sr, 73.0, 0.25);
        shimmerLpC = hba::dsp::butterworth(std::min(shimmerLpHz, 0.42 * sr), sr);
        energyTank.prepare(sr);
        tone.prepare(sr);
        limiter.prepare(sr);
        reset();
    }

    // What the room holds of its input: the delays, rings, diffusers, shimmer, tank, limiter and followers.
    void clearAudio() noexcept HBA_NONBLOCKING {
        controlCountdown = 0;
        smoothReady = false;
        for (auto& s : subSplit)
            s.reset();
        transientSplit.reset();
        envFollower = 0.0;
        for (auto& d : preDelay)
            d.reset();
        for (auto& b : dvnRing)
            b.reset();
        for (auto& ch : dvnDiffuser)
            for (auto& apf : ch)
                apf.reset();
        for (auto& d : fdnDelay)
            d.reset();
        for (auto& sh : fdnShelf)
            sh.reset();
        for (auto& x : fdnShelfCoefs)
            x = JotShelfCoefs{};
        for (auto& x : fdnChokeDrain)
            x = 1.0;
        for (auto& x : fdnDcIn)
            x = 0.0;
        for (auto& x : fdnDcOut)
            x = 0.0;
        for (auto& sh : shimmerShift)
            sh.reset();
        for (auto& lp : shimmerLp)
            lp.reset();
        energyTank.reset();
        tone.reset();
        limiter.reset();
        dvnValid = false;
        subCoefsValid = false;
        toneValid = false;
        scatterValid = false;
        ctrlCoefsValid = false;
        shimValid = false;
        fdnCoefsValid = false;
        fdnChokeValid = false;
        activePulseCount = 0;
        dvnSweeping = false;
        activeHold = 0.0;
        dvnMeanSq = 0.0;
        fdnMeanSq = 0.0;
        dvnRms = 0.0;
        fdnRms = 0.0;
        wallVel = 0.0;
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        notes.clear();
        lastNote = -1;
        targetNote = kKeyRootMidi;
        glidedNote = kKeyRootMidi;
        bendSemitones = 0.0;
        wheel = 0.0;
        slide = 0.0;
        aftertouch = 0.0;
        noteGate = false;
        freePpq = 0.0;
        noteAgeQuarters = 0.0;
        noteAgeSeconds = 0.0;
        freeSeconds = 0.0;
        modPlayback = {};
        releaseNotePpq = -1.0;
        noteSeed = 0;
        tickClock = {};
        smLineBaseMs = kFdnBaseMs;
        for (std::size_t i = 0; i < kFdnLines; ++i) {
            const double angle = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(kFdnLines);
            lfoCos[i] = std::cos(angle);
            lfoSin[i] = std::sin(angle);
        }
        pulsesDensity = -1.0;
        for (auto& x : sources)
            x = 0.0;
        for (auto& x : sends)
            x = 0.0;
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sr);
    }

    // Moves each pulse toward how much Density plays of it and says whether any moved. Each fades by itself over 12 ms:
    // gliding Density instead would still bring them in whole, one after another.
    bool glidePulses(double density) noexcept HBA_NONBLOCKING {
        if (pulsesDensity == density && !pulsesGliding)
            return false;
        const bool settle = pulsesDensity < 0.0;
        const double active = dvnActivePulses(density);
        pulsesDensity = density;
        pulsesGliding = false;
        pulsesPresent = 0;
        for (std::size_t i = 0; i < kDvnPulseCount; ++i) {
            const double to = std::clamp(active - static_cast<double>(i), 0.0, 1.0);
            const double away = to - pulsePresence[i];
            const bool gliding = !settle && std::abs(away) > 1.0e-5;
            pulsePresence[i] = gliding ? pulsePresence[i] + pulseCoef * away : to;
            pulsesGliding = pulsesGliding || gliding;
            if (pulsePresence[i] > 0.0)
                pulsesPresent = i + 1;
        }
        return true;
    }

    // Packs only active pulses into a contiguous array sorted by integer delay offset (streaming L2 cache hits).
    void rebuildActiveDvnPulses(double shape, double lenMs, double darkness) noexcept HBA_NONBLOCKING {
        const double lenSamples = std::max(16.0, lenMs * 0.001 * sr);
        const double baseW = dvnPulseWidthSamples(darkness, sr);
        const std::size_t ringMask = dvnRing[0].mask();

        std::array<double, kDvnPulseCount> rawW{};
        double sumSq = 0.0;
        for (std::size_t i = 0; i < pulsesPresent; ++i) {
            const double presence = pulsePresence[i];
            if (presence <= 1.0e-5)
                continue;
            const double w = presence * dvnContour(kDvnTable[i].normTime, shape);
            rawW[i] = w;
            sumSq += w * w;
        }
        const double normGain = sumSq > 1.0e-8 ? (1.0 / std::sqrt(sumSq)) : 0.0;

        activePulseCount = 0;
        for (std::size_t i = 0; i < pulsesPresent; ++i) {
            if (rawW[i] <= 1.0e-5)
                continue;
            const auto& pulse = kDvnTable[i];
            const double widthF = std::max(1.0, baseW * static_cast<double>(pulse.widthScale));
            const std::size_t w0 =
                std::max<std::size_t>(1u, std::min<std::size_t>(static_cast<std::size_t>(std::llround(widthF)),
                                                                ringMask > 4u ? ringMask - 4u : 1u));
            const double delayF = pulse.normTime * lenSamples;
            const std::size_t maxD0 = ringMask > w0 + dvnStereoOffset + 4u ? ringMask - w0 - dvnStereoOffset - 4u : 0u;
            const std::size_t d0 = std::min<std::size_t>(static_cast<std::size_t>(std::llround(delayF)), maxD0);
            const double g = rawW[i] * normGain * static_cast<double>(pulse.sign);
            const double pan = static_cast<double>(pulse.pan);
            ActivePulse ap{};
            ap.d0 = d0;
            ap.w0 = w0;
            ap.invScaleW = internal::BoxcarDelayBuffer::kInvScale / static_cast<double>(w0);
            ap.normTime = pulse.normTime;
            ap.widthScale = static_cast<double>(pulse.widthScale);
            ap.gMonoL = g * 0.5 * (1.0 - 0.35 * pan);
            ap.gMonoR = g * 0.5 * (1.0 + 0.35 * pan);
            ap.gSide = g * 0.325; // 0.65 * 0.5
            activePulses[activePulseCount++] = ap;
        }

        // Insertion sort ascending by d0 (<= 128 elements on parameter change -> sequential ring reads).
        for (std::size_t i = 1; i < activePulseCount; ++i) {
            const ActivePulse key = activePulses[i];
            std::size_t j = i;
            while (j > 0 && activePulses[j - 1].d0 > key.d0) {
                activePulses[j] = activePulses[j - 1];
                --j;
            }
            activePulses[j] = key;
        }
    }

    bool effectiveChokeNow(const Params& p) const noexcept HBA_NONBLOCKING {
        const bool manual = p.flag(ParamId::choke);
        const auto doorMode = static_cast<MidiDoor>(p.choice(ParamId::midiDoor));
        if (doorMode == MidiDoor::gate)
            return manual || !noteGate;
        if (doorMode == MidiDoor::choke)
            return manual || noteGate;
        return manual;
    }

    void runControlTick(const Params& params, const Transport& transport) noexcept HBA_NONBLOCKING {
        lastBpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, 20.0, 400.0) : 172.0;
        lastPpq = std::isfinite(transport.ppq) ? transport.ppq : 0.0;

        // Glide Key source
        const double glideSec = static_cast<double>(params[ParamId::glide]) * 0.001;
        if (glideSec <= 1.0e-4) {
            glidedNote = targetNote;
        } else {
            const double tickDt = dt * static_cast<double>(kControlInterval);
            const double coef = hba::dsp::onePoleCoef(glideSec / kFollowerTimeConstants, tickDt);
            glidedNote += coef * (targetNote - glidedNote);
        }

        // Fill non-modulator sources
        sources[static_cast<std::size_t>(ModSource::off)] = 0.0;
        sources[static_cast<std::size_t>(ModSource::env)] = std::clamp(envFollower, 0.0, 1.0);
        sources[static_cast<std::size_t>(ModSource::key)] = lastNote >= 0 ? keySourceValue(glidedNote) : 0.0;
        sources[static_cast<std::size_t>(ModSource::bend)] = bendSourceValue(bendSemitones);
        sources[static_cast<std::size_t>(ModSource::wheel)] = wheel;
        sources[static_cast<std::size_t>(ModSource::slide)] = slide;
        sources[static_cast<std::size_t>(ModSource::pressure)] = aftertouch;
        for (int k = 0; k < kMacroCount; ++k)
            sources[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(params[macroParam(k)]);

        const double ppq = transport.playing ? lastPpq : freePpq;
        tickClock = hba::dsp::LaneClock{ppq, noteAgeQuarters, freeSeconds, noteAgeSeconds, releaseNotePpq, noteSeed};

        modCfg = runModulators(params, routes, curves, tickClock, sources, motionPlayed, modPlayback);
        const auto sums = modSums(routes, sources, sends);
        played = playedParams(params, sums);
        played[ParamId::motion] = static_cast<float>(motionPlayed);
        for (int m = 0; m < kModCount; ++m) {
            const ParamId sp = modParam(m, ModField::speed);
            played[sp] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(played[sp])));
        }

        targetDvnLenMs = effectiveDvnLengthMs(played, lastBpm);
        targetPreDelayMs = effectivePreDelayMs(played, lastBpm);
        const auto [tDvn, tFdn] = chamberGains(static_cast<double>(played[ParamId::balance]));
        targetGDvn = tDvn;
        targetGFdn = tFdn;
        const auto [tDry, tWet] = mixGains(static_cast<double>(played[ParamId::mix]));
        targetDryG = tDry;
        targetWetG = tWet;
        targetInGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::inputGain]));
        targetOutGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::outputGain]));
        targetCeiling = hba::dsp::dbToGain(static_cast<double>(played[ParamId::ceiling]));
        const auto geom = static_cast<FdnGeometry>(played.choice(ParamId::geometry));
        const auto& targetGeomMs = fdnGeometryMs(geom);

        if (!smoothReady) {
            smDvnLength = targetDvnLenMs;
            smShape = static_cast<double>(played[ParamId::shape]);
            smDarkness = static_cast<double>(played[ParamId::darkness]);
            smPreDelayMs = targetPreDelayMs;
            smGDvn = targetGDvn;
            smGFdn = targetGFdn;
            smSize = static_cast<double>(played[ParamId::size]);
            smPrevSize = smSize;
            smLineBaseMs = targetGeomMs;
            smDecay = static_cast<double>(played[ParamId::decay]);
            smDecayTilt = static_cast<double>(played[ParamId::decayTilt]);
            smDiffusion = static_cast<double>(played[ParamId::diffusion]);
            smModDepth = static_cast<double>(played[ParamId::modDepth]);
            smShimmer = static_cast<double>(played[ParamId::shimmer]);
            smShimmerSpread = static_cast<double>(played[ParamId::shimmerSpread]);
            smDrive = static_cast<double>(played[ParamId::drive]);
            smLowCut = static_cast<double>(played[ParamId::lowCut]);
            smHighCut = static_cast<double>(played[ParamId::highCut]);
            smTilt = static_cast<double>(played[ParamId::tilt]);
            smWidth = static_cast<double>(played[ParamId::width]);
            smShield = static_cast<double>(played[ParamId::shield]);
            subLockRamp = played.flag(ParamId::subLock) ? 1.0 : 0.0;
            thaw = played.flag(ParamId::freeze) ? 0.0 : 1.0;
            smDuck = static_cast<double>(played[ParamId::duck]);
            smDryG = targetDryG;
            smWetG = targetWetG;
            smInGain = targetInGain;
            smOutGain = targetOutGain;
            smCeiling = targetCeiling;
            smChokeGate = effectiveChokeNow(played) ? 0.0 : 1.0;
            smoothReady = true;
        }

        // Smooth geometry delay table transitions at control rate (click-free morph with Doppler feel).
        bool geomMoved = false;
        for (std::size_t line = 0; line < kFdnLines; ++line) {
            const double diff = targetGeomMs[line] - smLineBaseMs[line];
            if (std::abs(diff) > 1.0e-5) {
                smLineBaseMs[line] += geomCoef * diff;
                geomMoved = true;
            } else {
                smLineBaseMs[line] = targetGeomMs[line];
            }
        }

        // Detect active DVN length/darkness motion so settled presets take the 1-tap streaming fast path.
        dvnSweeping = std::abs(smDvnLength - targetDvnLenMs) > 0.08 ||
                      std::abs(smDarkness - static_cast<double>(played[ParamId::darkness])) > 0.002;
        if (glidePulses(static_cast<double>(played[ParamId::dvnDensity])) || !dvnValid ||
            std::abs(smShape - lastDvnShape) > 1.0e-5 || std::abs(smDvnLength - lastDvnLen) > 1.0e-4 ||
            std::abs(smDarkness - lastDvnDarkness) > 1.0e-5) {
            rebuildActiveDvnPulses(smShape, smDvnLength, smDarkness);
            lastDvnShape = smShape;
            lastDvnLen = smDvnLength;
            lastDvnDarkness = smDarkness;
            dvnValid = true;
        }

        // Precompute slow-varying transcendentals at control rate (kControlInterval = 8 samples) only when inputs move.
        if (!subCoefsValid || std::abs(smLowCut - lastSubLowCut) > 1.0e-4) {
            subCoefs = hba::dsp::butterworth(std::clamp(smLowCut, 20.0, 0.45 * sr), sr);
            lastSubLowCut = smLowCut;
            subCoefsValid = true;
        }
        if (!toneValid || std::abs(smLowCut - lastToneLowCut) > 1.0e-4 ||
            std::abs(smHighCut - lastToneHighCut) > 1.0e-3 || std::abs(smTilt - lastToneTilt) > 1.0e-4) {
            tone.update(smLowCut, smHighCut, smTilt);
            lastToneLowCut = smLowCut;
            lastToneHighCut = smHighCut;
            lastToneTilt = smTilt;
            toneValid = true;
        }
        if (!scatterValid || std::abs(smDiffusion - lastScatterDiff) > 1.0e-5) {
            scatter = hba::dsp::KroneckerScattering8::make(smDiffusion);
            lastScatterDiff = smDiffusion;
            scatterValid = true;
        }

        const double envAtk = static_cast<double>(played[ParamId::envAttack]);
        const double envRel = static_cast<double>(played[ParamId::envRelease]);
        const double envSens = static_cast<double>(played[ParamId::envSens]);
        const double dopp = std::clamp(static_cast<double>(played[ParamId::doppler]), 0.0, 1.0);
        const double modRate = static_cast<double>(played[ParamId::modRate]);
        if (!ctrlCoefsValid || envAtk != lastEnvAtk) {
            const double atkSec = std::max(0.001, envAtk * 0.001);
            envAtkCoef = hba::dsp::onePoleCoef(atkSec / kFollowerTimeConstants, dt);
            lastEnvAtk = envAtk;
        }
        if (!ctrlCoefsValid || envRel != lastEnvRel) {
            const double relSec = std::max(0.010, envRel * 0.001);
            envRelCoef = hba::dsp::onePoleCoef(relSec / kFollowerTimeConstants, dt);
            lastEnvRel = envRel;
        }
        if (!ctrlCoefsValid || envSens != lastEnvSens) {
            sensGain = hba::dsp::dbToGain(envSens);
            lastEnvSens = envSens;
        }
        if (!ctrlCoefsValid || dopp != lastDoppler) {
            const double sizeTau = 0.022 + 0.420 * dopp * dopp;
            sizeCoef = hba::dsp::onePoleCoef(sizeTau, dt);
            lastDoppler = dopp;
        }
        if (!ctrlCoefsValid || modRate != lastModRate) {
            const double modAngle = hba::dsp::kTwoPi * modRate * dt;
            lfoStepCos = std::cos(modAngle);
            lfoStepSin = std::sin(modAngle);
            lastModRate = modRate;
        }
        ctrlCoefsValid = true;

        const double doorSec = std::max(0.002, static_cast<double>(played[ParamId::chokeTime]) * 0.001);
        doorStep = dt / doorSec;

        // First-order Newton renormalization keeps quadrature chorus oscillators unit-length without sqrt.
        for (std::size_t line = 0; line < kFdnLines; ++line) {
            const double inv = 1.5 - 0.5 * (lfoCos[line] * lfoCos[line] + lfoSin[line] * lfoSin[line]);
            lfoCos[line] *= inv;
            lfoSin[line] *= inv;
        }

        // Decorrelated stereo shimmer pitch ratios.
        const auto shiftMode = static_cast<ShimmerShift>(played.choice(ParamId::shimmerShift));
        if (!shimValid || shiftMode != lastShiftMode || std::abs(smShimmerSpread - lastShimSpread) > 1.0e-5) {
            const auto [rL, rR] = shimmerRatios(shiftMode, smShimmerSpread);
            shimRatioL = rL;
            shimRatioR = rR;
            lastShiftMode = shiftMode;
            lastShimSpread = smShimmerSpread;
            shimValid = true;
        }

        // Exact 1st-order Jot multiband absorption shelf + Choke drain per FDN line.
        if (!fdnCoefsValid || geomMoved || std::abs(smSize - lastFdnSize) > 1.0e-5 ||
            std::abs(smDecay - lastFdnDecay) > 1.0e-3 || std::abs(smDecayTilt - lastFdnDecayTilt) > 1.0e-5) {
            for (std::size_t line = 0; line < kFdnLines; ++line) {
                const double delaySec = std::max(0.0025, smLineBaseMs[line] * smSize * 0.001);
                fdnShelfCoefs[line] = JotShelfCoefs::make(delaySec, smDecay * 0.001, smDecayTilt, false, sr);
            }
            lastFdnSize = smSize;
            lastFdnDecay = smDecay;
            lastFdnDecayTilt = smDecayTilt;
            fdnCoefsValid = true;
        }
        const bool chokeNow = effectiveChokeNow(played);
        if (chokeNow && (!fdnChokeValid || geomMoved || std::abs(smSize - lastChokeSize) > 1.0e-5 ||
                         std::abs(doorSec - lastChokeDoorSec) > 1.0e-5)) {
            const double denom = std::max(0.015, doorSec * 2.0);
            for (std::size_t line = 0; line < kFdnLines; ++line) {
                const double delaySec = std::max(0.0025, smLineBaseMs[line] * smSize * 0.001);
                fdnChokeDrain[line] = std::pow(0.0005, delaySec / denom);
            }
            lastChokeSize = smSize;
            lastChokeDoorSec = doorSec;
        }
        fdnChokeValid = chokeNow; // worked out anew each time the door shuts
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int /*maxBlockSize*/) { impl_->prepare(sampleRate); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }

void Engine::noteOn(int midiNote, int channel) noexcept HBA_NONBLOCKING {
    const int n = std::clamp(midiNote, 0, 127);
    impl_->notes.press(n, channel);
    impl_->lastNote = n;
    impl_->targetNote = static_cast<double>(n);
    if (!impl_->noteGate)
        impl_->glidedNote = impl_->targetNote;
    impl_->noteGate = true;
    impl_->noteAgeQuarters = 0.0;
    impl_->noteAgeSeconds = 0.0;
    impl_->releaseNotePpq = -1.0;
    ++impl_->noteSeed;
}

void Engine::noteOff(int midiNote, int channel) noexcept HBA_NONBLOCKING {
    if (!impl_->notes.release(std::clamp(midiNote, 0, 127), channel))
        return;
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

int Engine::latencySamples() const noexcept HBA_NONBLOCKING { return impl_->limiter.latency(); }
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

    const double sr = std::max(impl_->sr, 8000.0);
    const double latencySec = static_cast<double>(latencySamples()) / sr;
    const double maxInDb = std::max(0.0, reach(ParamId::inputGain, true));
    const double maxOutDb = std::max(0.0, reach(ParamId::outputGain, true));
    const double maxTiltDb =
        0.5 * std::max(std::abs(reach(ParamId::tilt, true)), std::abs(reach(ParamId::tilt, false)));
    const double maxDrive = std::clamp(reach(ParamId::drive, true), 0.0, 1.0);
    const double busDriveGain = 1.0 + 1.6 * maxDrive;
    const double driveLiftDb = 20.0 * std::log10(std::max(1.0, busDriveGain));
    const double totalLiftDb = maxInDb + maxOutDb + maxTiltDb + driveLiftDb + 6.0;

    // Worst-case DVN early/mid span (including synced window/pre-delay bounds, boxcar width, and stereo diffuser).
    const double preDelaySec = 0.001 * (params.flag(ParamId::preDelaySync) ? 250.0 : reach(ParamId::preDelay, true));
    const double dvnLenSec = 0.001 * (params.flag(ParamId::dvnSync) ? 2000.0 : reach(ParamId::dvnLength, true)) + 0.12;

    // Worst-case FDN RT60 across Jot multiband Decay Tilt endpoints and shimmer pitch-shifter buffer latency.
    const double maxDecaySec = 0.001 * reach(ParamId::decay, true);
    const double loTilt = reach(ParamId::decayTilt, false);
    const double hiTilt = reach(ParamId::decayTilt, true);
    const auto [rtLoA, rtHiA] = fdnBandRt60(maxDecaySec, loTilt);
    const auto [rtLoB, rtHiB] = fdnBandRt60(maxDecaySec, hiTilt);
    const double maxBandRt60 = std::max(std::max(rtLoA, rtHiA), std::max(rtLoB, rtHiB));
    const double maxShim = std::clamp(reach(ParamId::shimmer, true), 0.0, 1.0);
    const auto fdnRingSec = [&](double feedDb) {
        return maxBandRt60 * (1.0 + 0.18 * maxShim) * (90.0 + totalLiftDb + feedDb) / 60.0 + 0.25;
    };
    // The FDN rings from the input itself, and from the velvet window's last pulses.
    const double chamberSec = std::max(fdnRingSec(0.0), dvnLenSec + fdnRingSec(20.0 * std::log10(kVelvetToFdn)));

    // Post-chamber filter tails: LR4 lowCut crossover + 8 Hz DC blocker.
    const double minLowCut = std::max(20.0, reach(ParamId::lowCut, false));
    const double nepers = (90.0 + totalLiftDb) / 20.0 * std::log(10.0);
    const double splitTau = std::sqrt(2.0) / (hba::dsp::kTwoPi * minLowCut);
    const double dcTau = 1.0 / (hba::dsp::kTwoPi * 8.0);
    const double filterRing = (splitTau + dcTau) * (nepers + 3.0);

    return latencySec + preDelaySec + chamberSec + filterRing + 0.15;
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    hba::dsp::ScopedFlushDenormals flushDenormals;
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    auto& d = *impl_;
    const double dt = d.dt;
    const double smoothFast = d.smoothFast;
    const double smoothSlow = d.smoothSlow;
    const double rmsCoef = d.rmsCoef;
    const double dcCoef = d.dcCoef;

    double inPeakL = 0.0, inPeakR = 0.0;
    double outPeakL = 0.0, outPeakR = 0.0;
    double minLimGain = 1.0;
    double lastDuckGain = 1.0;

    const bool useSidechain =
        params.choice(ParamId::envSource) == static_cast<int>(EnvSource::sidechain) && scLeft != nullptr;

    for (int i = 0; i < numSamples; ++i) {
        if (d.controlCountdown <= 0) {
            Transport localT = transport;
            const double qPerSample = (std::isfinite(transport.bpm) ? transport.bpm : 172.0) / 60.0 * dt;
            localT.ppq += qPerSample * static_cast<double>(i);
            d.runControlTick(params, localT);
            d.controlCountdown = kControlInterval;
        }
        --d.controlCountdown;

        // Advance Motion clocks
        const double qStep = d.lastBpm / 60.0 * dt;
        d.freeSeconds += dt;
        if (!transport.playing)
            d.freePpq += qStep;
        else
            d.freePpq = transport.ppq + qStep * static_cast<double>(i);
        d.noteAgeSeconds += dt;
        d.noteAgeQuarters += qStep;

        const Params& p = d.played;
        const bool subLock = p.flag(ParamId::subLock);
        const bool freeze = p.flag(ParamId::freeze);
        const bool chokeOn = d.effectiveChokeNow(p);
        const bool limitOn = p.flag(ParamId::limit);

        // Smooth continuous targets (zero per-sample pow/cos/sin)
        d.smDvnLength += smoothSlow * (d.targetDvnLenMs - d.smDvnLength);
        d.smShape += smoothFast * (static_cast<double>(p[ParamId::shape]) - d.smShape);
        d.smDarkness += smoothFast * (static_cast<double>(p[ParamId::darkness]) - d.smDarkness);
        d.smPreDelayMs += smoothSlow * (d.targetPreDelayMs - d.smPreDelayMs);
        d.smGDvn += smoothFast * (d.targetGDvn - d.smGDvn);
        d.smGFdn += smoothFast * (d.targetGFdn - d.smGFdn);

        // Doppler physical wall inertia
        d.smPrevSize = d.smSize;
        d.smSize += d.sizeCoef * (static_cast<double>(p[ParamId::size]) - d.smSize);
        const double instantVel = (d.smSize - d.smPrevSize) * d.sr;
        d.wallVel += rmsCoef * (std::clamp(instantVel * 0.45, -1.0, 1.0) - d.wallVel);

        d.smDecay += smoothFast * (static_cast<double>(p[ParamId::decay]) - d.smDecay);
        d.smDecayTilt += smoothFast * (static_cast<double>(p[ParamId::decayTilt]) - d.smDecayTilt);
        d.smDiffusion += smoothFast * (static_cast<double>(p[ParamId::diffusion]) - d.smDiffusion);
        d.smModDepth += smoothFast * (static_cast<double>(p[ParamId::modDepth]) - d.smModDepth);
        d.smShimmer += smoothFast * (static_cast<double>(p[ParamId::shimmer]) - d.smShimmer);
        d.smShimmerSpread += smoothFast * (static_cast<double>(p[ParamId::shimmerSpread]) - d.smShimmerSpread);
        d.smDrive += smoothFast * (static_cast<double>(p[ParamId::drive]) - d.smDrive);
        d.smLowCut += smoothFast * (static_cast<double>(p[ParamId::lowCut]) - d.smLowCut);
        d.smHighCut += smoothFast * (static_cast<double>(p[ParamId::highCut]) - d.smHighCut);
        d.smTilt += smoothFast * (static_cast<double>(p[ParamId::tilt]) - d.smTilt);
        d.smWidth += smoothFast * (static_cast<double>(p[ParamId::width]) - d.smWidth);
        d.smShield += smoothFast * (static_cast<double>(p[ParamId::shield]) - d.smShield);
        d.smDuck += smoothFast * (static_cast<double>(p[ParamId::duck]) - d.smDuck);
        d.smDryG += smoothFast * (d.targetDryG - d.smDryG);
        d.smWetG += smoothFast * (d.targetWetG - d.smWetG);
        d.smInGain += smoothFast * (d.targetInGain - d.smInGain);
        d.smOutGain += smoothFast * (d.targetOutGain - d.smOutGain);
        d.smCeiling += smoothFast * (d.targetCeiling - d.smCeiling);

        // Choke door smoothstep ramp (manual Choke or playable MIDI Door)
        if (chokeOn)
            d.smChokeGate = std::max(0.0, d.smChokeGate - d.doorStep);
        else
            d.smChokeGate = std::min(1.0, d.smChokeGate + d.doorStep);
        const double doorGain = d.smChokeGate * d.smChokeGate * (3.0 - 2.0 * d.smChokeGate);

        // Input conditioning
        const double rawL = std::isfinite(left[i]) ? static_cast<double>(left[i]) : 0.0;
        const double rawR = std::isfinite(right[i]) ? static_cast<double>(right[i]) : 0.0;
        const double inL = rawL * d.smInGain;
        const double inR = rawR * d.smInGain;
        inPeakL = std::max(inPeakL, std::abs(inL));
        inPeakR = std::max(inPeakR, std::abs(inR));

        // Envelope follower (Input or Sidechain)
        const double detL = useSidechain ? (std::isfinite(scLeft[i]) ? static_cast<double>(scLeft[i]) : 0.0) : inL;
        const double detR =
            useSidechain ? (scRight != nullptr && std::isfinite(scRight[i]) ? static_cast<double>(scRight[i]) : detL)
                         : inR;
        const double envTarget = std::clamp(std::max(std::abs(detL), std::abs(detR)) * d.sensGain, 0.0, 1.0);
        const double envCoef = envTarget > d.envFollower ? d.envAtkCoef : d.envRelCoef;
        d.envFollower += envCoef * (envTarget - d.envFollower);

        // LR4 Sub Shield split: Lr4Split's low + high outputs already sum to an exact 0.00 dB allpass,
        // so monoSub + hiL/hiR preserves a dead-flat dry frequency response with zero crossover notch.
        double subL = 0.0, hiL = inL;
        double subR = 0.0, hiR = inR;
        double dryL = inL, dryR = inR;
        if (subLock && d.subLockRamp <= 0.0)
            for (auto& s : d.subSplit)
                s.reset();
        d.subLockRamp =
            subLock ? std::min(1.0, d.subLockRamp + d.switchStep) : std::max(0.0, d.subLockRamp - d.switchStep);
        if (d.subLockRamp > 0.0) {
            d.subSplit[0].process(d.subCoefs, inL, subL, hiL);
            d.subSplit[1].process(d.subCoefs, inR, subR, hiR);
            const double lock = d.subLockRamp * d.subLockRamp * (3.0 - 2.0 * d.subLockRamp);
            const double monoSub = 0.5 * (subL + subR);
            dryL = (1.0 - lock) * inL + lock * (monoSub + hiL);
            dryR = (1.0 - lock) * inR + lock * (monoSub + hiR);
            hiL = (1.0 - lock) * inL + lock * hiL;
            hiR = (1.0 - lock) * inR + lock * hiR;
        }

        // Transient Shield: keeps sharp drum attacks out of the wet chamber while dry path stays untouched
        // and 100% wet Send mode stays purely wet with zero dry transient bleed.
        double transL = 0.0, transR = 0.0;
        double bodyL = hiL, bodyR = hiR;
        d.transientSplit.process(hiL, hiR, d.smShield, 0.55, transL, transR, bodyL, bodyR);

        // Feed wet input (muted cleanly on Freeze so frozen cloud sustains purely)
        d.thaw = freeze ? std::max(0.0, d.thaw - d.switchStep) : std::min(1.0, d.thaw + d.switchStep);
        const double live = d.thaw * d.thaw * (3.0 - 2.0 * d.thaw);
        const auto held = [live](double whenLive, double whenFrozen) {
            return live * whenLive + (1.0 - live) * whenFrozen;
        };
        const double feedScale = live * doorGain;
        const double feedL = bodyL * feedScale;
        const double feedR = bodyR * feedScale;

        // Pre-delay (continuous fractional Hermite all the way down to 0.00 ms)
        d.preDelay[0].push(feedL);
        d.preDelay[1].push(feedR);
        const double preSamples = std::max(0.0, d.smPreDelayMs * 0.001 * d.sr);
        const double preL = d.preDelay[0].read(preSamples);
        const double preR = d.preDelay[1].read(preSamples);

        // === CHAMBER 1: DARK VELVET NOISE (DVN) ===
        d.dvnRing[0].push(preL);
        d.dvnRing[1].push(preR);
        double dvnL = 0.0, dvnR = 0.0;
        if (!d.dvnSweeping) {
            // Fast streaming L2 path: active pulses pre-sorted by delay offset, 1 boxcar lookup/channel.
            for (std::size_t k = 0; k < d.activePulseCount; ++k) {
                const auto& ap = d.activePulses[k];
                const double sL = d.dvnRing[0].boxcarFast(ap.d0, ap.w0, ap.invScaleW);
                const double sR = d.dvnRing[1].boxcarFast(ap.d0 + d.dvnStereoOffset, ap.w0, ap.invScaleW);
                const double sum = sL + sR;
                const double diff = sL - sR;
                dvnL += ap.gMonoL * sum + ap.gSide * diff;
                dvnR += ap.gMonoR * sum - ap.gSide * diff;
            }
        } else {
            // Continuous bilinear sweep path when Window or Darkness is actively moving.
            const double dvnLenSamples = std::max(16.0, d.smDvnLength * 0.001 * d.sr);
            const double basePulseWidth = dvnPulseWidthSamples(d.smDarkness, d.sr);
            const double stereoOff = static_cast<double>(d.dvnStereoOffset);
            for (std::size_t k = 0; k < d.activePulseCount; ++k) {
                const auto& ap = d.activePulses[k];
                const double delayK = ap.normTime * dvnLenSamples;
                const double widthK = std::max(1.0, basePulseWidth * ap.widthScale);
                const double sL = d.dvnRing[0].readBoxcar(delayK, widthK);
                const double sR = d.dvnRing[1].readBoxcar(delayK + stereoOff, widthK);
                const double sum = sL + sR;
                const double diff = sL - sR;
                dvnL += ap.gMonoL * sum + ap.gSide * diff;
                dvnR += ap.gMonoR * sum - ap.gSide * diff;
            }
        }
        // 2-stage short stereo Schroeder allpass turns sparse pulses into a dense velvet cloud.
        const double dvnDiffG1 = 0.22 + 0.34 * d.smDiffusion;
        const double dvnDiffG2 = 0.18 + 0.30 * d.smDiffusion;
        dvnL = d.dvnDiffuser[0][1].process(d.dvnDiffuser[0][0].process(dvnL, dvnDiffG1), dvnDiffG2);
        dvnR = d.dvnDiffuser[1][1].process(d.dvnDiffuser[1][0].process(dvnR, dvnDiffG1), dvnDiffG2);

        // === CHAMBER 2: 8x8 KRONECKER NONLINEAR SHIMMER & DOPPLER FDN ===
        const double modDepthMs = d.smModDepth * 1.4 * std::min(1.5, d.smSize);
        const double stepC = d.lfoStepCos;
        const double stepS = d.lfoStepSin;

        std::array<double, kFdnLines> lineOut{};
        for (std::size_t line = 0; line < kFdnLines; ++line) {
            const double cOld = d.lfoCos[line];
            const double sOld = d.lfoSin[line];
            d.lfoCos[line] = cOld * stepC - sOld * stepS;
            d.lfoSin[line] = sOld * stepC + cOld * stepS;
            const double delayMs = std::max(2.5, d.smLineBaseMs[line] * d.smSize + modDepthMs * d.lfoSin[line]);
            const double delaySamples = delayMs * 0.001 * d.sr;
            double tap = d.fdnDelay[line].readBeforePush(delaySamples);

            // Jot exact 1st-order multiband absorption shelf (handles RT60 + Decay Tilt passively) + Choke drain, which
            // comes and goes with the door.
            tap = held(d.fdnShelf[line].process(d.fdnShelfCoefs[line], tap), tap) *
                  (1.0 - (1.0 - doorGain) * (1.0 - d.fdnChokeDrain[line]));

            // DC blocker prevents sub-Hz offset buildup under asymmetric nonlinear drive.
            const double dcOut = tap - d.fdnDcIn[line] + dcCoef * d.fdnDcOut[line];
            d.fdnDcIn[line] = tap;
            d.fdnDcOut[line] = dcOut;
            lineOut[line] = d.fdnDcOut[line];
        }

        // DAFx-26 in-loop nonlinear shimmer: stereo FDN sum into quadrature prime-window pitch shifters.
        const double fdnBusL = 0.35355339059327373 * (lineOut[0] - lineOut[2] + lineOut[4] - lineOut[6]);
        const double fdnBusR = 0.35355339059327373 * (lineOut[1] + lineOut[3] - lineOut[5] - lineOut[7]);

        // At Shimmer 0 the shifters still hear the tail, so turning it up never opens them on silence.
        double shimL = 0.0, shimR = 0.0;
        if (d.smShimmer > 1.0e-4) {
            shimL = d.shimmerLp[0].lowpass(d.shimmerLpC, d.shimmerShift[0].process(fdnBusL, d.shimRatioL));
            shimR = d.shimmerLp[1].lowpass(d.shimmerLpC, d.shimmerShift[1].process(fdnBusR, d.shimRatioR));
        } else {
            d.shimmerShift[0].hear(fdnBusL);
            d.shimmerShift[1].hear(fdnBusR);
        }

        // Exact norm-preserving 8x8 Kronecker Givens scattering matrix (precomputed at control tick).
        std::array<double, kFdnLines> scattered = lineOut;
        d.scatter.apply(scattered);

        // Passive energy-tank regulation keeps nonlinear shimmer + drive strictly bounded.
        const double tankG = d.energyTank.regulate(scattered, held(0.65, 0.32));

        const double fdnInL = preL + kVelvetToFdn * dvnL;
        const double fdnInR = preR + kVelvetToFdn * dvnR;
        const double shim = d.smShimmer;
        const double dryLoop = held(std::sqrt(std::max(0.70, 1.0 - 0.30 * shim * shim)), 1.0);
        const double shimLoop = held(0.74, 0.35) * shim;
        constexpr double kInj = 0.35355339059327373; // 1/sqrt(8)
        const std::array<double, kFdnLines> inj{
            kInj * fdnInL, kInj * fdnInR,  -kInj * fdnInL, kInj * fdnInR,
            kInj * fdnInL, -kInj * fdnInR, -kInj * fdnInL, -kInj * fdnInR,
        };
        const std::array<double, kFdnLines> shimInj{
            0.5 * shimL, 0.5 * shimR, -0.5 * shimL, 0.5 * shimR, 0.5 * shimL, -0.5 * shimR, -0.5 * shimL, -0.5 * shimR,
        };

        for (std::size_t line = 0; line < kFdnLines; ++line) {
            double fb = (scattered[line] * dryLoop + shimLoop * shimInj[line]) * tankG;
            if (live > 0.0)
                fb = held(evalLoopDrive(fb, d.smDrive), fb);
            d.fdnDelay[line].push(inj[line] + fb);
        }

        // Balance DVN early/mid chamber against FDN late tail (equal power) and apply Choke door.
        const double fdnOutL = fdnBusL * (1.0 - 0.18 * shim) + shimL * (0.55 * shim);
        const double fdnOutR = fdnBusR * (1.0 - 0.18 * shim) + shimR * (0.55 * shim);
        double wetL = (d.smGDvn * dvnL + d.smGFdn * fdnOutL) * doorGain;
        double wetR = (d.smGDvn * dvnR + d.smGFdn * fdnOutR) * doorGain;

        // Post-chamber warm asymmetric harmonic saturation (exact identity when drive == 0).
        wetL = evalBusDrive(wetL, d.smDrive);
        wetR = evalBusDrive(wetR, d.smDrive);

        // Wet Tone stage (exact bilinear LR4 HP + SVF LP + 1 kHz Tilt; coefficients updated at control rate).
        wetL = d.tone.processChannel(0, wetL);
        wetR = d.tone.processChannel(1, wetR);

        // Stereo width above sub split (M/S scaling).
        const double wetMid = 0.5 * (wetL + wetR);
        const double wetSide = 0.5 * (wetL - wetR) * d.smWidth;
        wetL = wetMid + wetSide;
        wetR = wetMid - wetSide;

        // Ducking (follower carves space cleanly under kicks/snares/vocals).
        const double duckGain = std::clamp(1.0 - d.smDuck * d.envFollower, 0.0, 1.0);
        lastDuckGain = duckGain;
        wetL *= duckGain;
        wetR *= duckGain;

        // Track live chamber mean-square energy per sample (sqrt once per block).
        d.dvnMeanSq += rmsCoef * (0.5 * (dvnL * dvnL + dvnR * dvnR) - d.dvnMeanSq);
        d.fdnMeanSq += rmsCoef * (0.5 * (fdnBusL * fdnBusL + fdnBusR * fdnBusR) - d.fdnMeanSq);

        // Equal-power dry/wet blend: preserves dry punch on inserts, stays 100% pure wet on Send tracks.
        double outL = (d.smDryG * dryL + d.smWetG * wetL) * d.smOutGain;
        double outR = (d.smDryG * dryR + d.smWetG * wetR) * d.smOutGain;

        // Constant-latency look-ahead peak safety limiter.
        d.limiter.process(outL, outR, d.smCeiling, limitOn ? 1.0 : 0.0);
        minLimGain = std::min(minLimGain, d.limiter.gain());

        outPeakL = std::max(outPeakL, std::abs(outL));
        outPeakR = std::max(outPeakR, std::abs(outR));

        left[i] = static_cast<float>(outL);
        right[i] = static_cast<float>(outR);
    }

    d.dvnRms = std::min(1.0, std::sqrt(std::max(0.0, d.dvnMeanSq)) * 2.5);
    d.fdnRms = std::min(1.0, std::sqrt(std::max(0.0, d.fdnMeanSq)) * 2.5);

    // Activity tracking (holds pictures live while audio or reverb tail is sounding).
    const double blockMax = std::max(std::max(inPeakL, inPeakR), std::max(outPeakL, outPeakR));
    const double blockSec = static_cast<double>(numSamples) * dt;
    if (blockMax > kActiveThreshold || d.noteGate || d.fdnRms > 0.002 || d.dvnRms > 0.002)
        d.activeHold = kActiveHoldSeconds;
    else
        d.activeHold = std::max(0.0, d.activeHold - blockSec);

    // Publish telemetry snapshot.
    auto& t = d.telemetry;
    t.sampleRate = static_cast<float>(d.sr);
    t.bpm = static_cast<float>(d.lastBpm);
    t.active = d.activeHold > 0.0;
    t.note = d.lastNote;
    t.noteHeld = d.noteGate;
    t.envLevel = static_cast<float>(d.envFollower);
    t.duckGain = static_cast<float>(lastDuckGain);
    t.chokeGate = static_cast<float>(d.smChokeGate);
    t.dvnLevel = static_cast<float>(d.dvnRms);
    t.fdnLevel = static_cast<float>(d.fdnRms);
    t.tankGain = static_cast<float>(d.energyTank.gain());
    t.wallVelocity = static_cast<float>(d.wallVel);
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

} // namespace ap
