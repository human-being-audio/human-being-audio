// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pf/engine.h"

#include "control_memo.h"
#include "pole_zero.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace pf {

namespace {
constexpr double kControlRateSec = 0.004; // 4 ms parameter smoothing
constexpr double kStageMorphSec = 0.006;  // 6 ms log-polar Z-plane cube morphing
constexpr double kStageEnableSec = 0.008; // 8 ms 4P/8P/12P/14P stage fade
constexpr double kModeXfadeSec = 0.010;   // 10 ms topology/drivePos/routing crossfade
constexpr int kMaxHeldNotes = 16;
constexpr double kRootHz = 43.653528929125486; // F1: Key's 0, the Pitch Sine's frequency at Freq 0
constexpr double kActiveFloor = 1.0e-4;        // -80 dBFS: below it the input is silence
constexpr double kActiveHoldSec = 0.3;
} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int osFactor = 4;
    double osRate = 192000.0;
    double controlCoef = 0.01;
    double stageMorphCoef = 0.02;
    double stageEnableCoef = 0.005;
    double xfadeStep = 0.002;

    // Exact 0.00 dB flat LR4 Sub Lock crossover + Dome Hilbert reference alignment:
    //   Sub = subFit(LR4_LP(inMono))
    //   Pre-lattice high = LR4_HP(in)  (-39 dB at f0/3 -> prevents drive IM in sub band)
    //   Post-lattice Mid passes unfiltered at subSplit -> Sub + WetMid == exact 0.00 dB LR4_AP!
    //   Post-lattice Side runs LR4_HP(subSplit) so sub band stays < -65 dB strictly mono!
    // (pf/response.h draws this path: EffectResponse::at.)
    std::array<hba::dsp::Lr4Split, 2> subSplit{};
    hba::dsp::Lr4Highpass postSideHp{};
    std::array<hba::dsp::Lr4Allpass, 2> dryAp{};
    hba::dsp::PhaseRotator subFit{};
    std::array<hba::dsp::PhaseRotator, 2> wetFitRef{};
    std::array<hba::dsp::PhaseRotator, 2> dryFitRef{};

    // Matched HIIR upsamplers/decimators for wet L/R, dry L/R, mono sub, and audio-rate FM.
    std::array<hba::dsp::Oversampler, 2> wetOs{};
    std::array<hba::dsp::Oversampler, 2> dryOs{};
    hba::dsp::Oversampler subOs{};
    hba::dsp::Oversampler fmOs{};

    // Primary lattice + standby crossfade lattice (only active during 10 ms mode switches).
    std::array<dsp::PoleZeroLattice, 2> lattice{};
    std::array<dsp::PoleZeroLattice, 2> xfadeLattice{};
    Topology activeTopology = Topology::serial;
    DrivePos activeDrivePos = DrivePos::inter;
    StereoMode activeStereoMode = StereoMode::stereo;
    Topology prevTopology = Topology::serial;
    DrivePos prevDrivePos = DrivePos::inter;
    StereoMode prevStereoMode = StereoMode::stereo;
    double xfadeMix = 1.0;
    bool modeInitialised = false;

    // 2-oversampled-sample alignment shift registers for dry L/R, sub, and M/S pass-through.
    std::array<std::array<double, 2>, 2> dryOsDelay{};
    std::array<double, 2> subOsDelay{};
    std::array<double, 2> msPassDelay{};
    std::array<double, 2> xfadeMsPassDelay{};

    hba::dsp::Limiter limiter{};

    hba::dsp::Smoother morphX{}, morphY{}, morphZ{}, freq{}, res{}, transform{}, drive{}, asym{}, spread{}, mix{},
        subLock{}, subSplitHz{}, inputGain{}, outputGain{}, limitAmt{}, ceiling{}, fmAmount{}, envSensGain{};

    // Fit's angle, turning to a new one by the shorter arc: along the chord a half turn would cross the centre and flip
    // the sign in one sample.
    struct Turn {
        double cosine = 1.0, sine = 0.0;
        bool primed = false;
        void reset() noexcept HBA_NONBLOCKING { primed = false; }
        void step(double targetCos, double targetSin, double coef) noexcept HBA_NONBLOCKING {
            const double along = cosine * targetCos + sine * targetSin;
            const double across = cosine * targetSin - sine * targetCos;
            if (!primed || (along > 0.0 && std::abs(across) < 1.0e-9)) {
                cosine = targetCos;
                sine = targetSin;
                primed = true;
                return;
            }
            const double turn = coef * std::atan2(across, along);
            const double c = std::cos(turn), s = std::sin(turn), from = cosine;
            cosine = from * c - sine * s;
            sine = sine * c + from * s;
        }
    };
    Turn fitTurn{};

    // Per-stage log-polar smoothers (L & R) for click-free Cube morphing.
    struct SmoothStage {
        dsp::LogSmoother logPoleHz{}, logPoleQ{}, logZeroHz{}, logZeroQ{};
        void reset() noexcept HBA_NONBLOCKING {
            logPoleHz.reset();
            logPoleQ.reset();
            logZeroHz.reset();
            logZeroQ.reset();
        }
    };
    // The resolved lattice and each section's coefficients, as the control tick last made them.
    struct ResolveKey {
        std::array<std::uint32_t, 7> values{};
        int stages = 0;
        int topology = 0;
        friend bool operator==(const ResolveKey&, const ResolveKey&) = default;
    };
    ResolveKey resolvedFor{};
    bool resolvedMade = false;
    ResolvedLattice resolvedL{}, resolvedR{};
    std::array<SectionSpec, kNumStages> specL{}, specR{};
    bool specsMade = false;
    dsp::Memo<hba::dsp::SvfCoefs> splitMemo{};
    dsp::Memo<double> attackMemo{}, releaseMemo{}, inGainMemo{}, envSensMemo{}, outGainMemo{}, ceilingMemo{};
    dsp::Memo<std::array<double, 2>> fitMemo{};
    std::array<SmoothStage, kNumStages> smStagesL{};
    std::array<SmoothStage, kNumStages> smStagesR{};
    hba::dsp::Smoother smMakeupL{}, smMakeupR{};
    std::array<hba::dsp::Smoother, kNumStages> smStageEnable{};

    double envState = 0.0;
    double fmSinePhase = 0.0;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    ImprintData imprint{};
    PreparedCube cube{};
    int preparedCube = -1;

    // Monophonic note stack: the last note held is the Key source.
    std::array<int, kMaxHeldNotes> noteStack{};
    int noteCount = 0;
    int activeNote = -1;
    double glideSt = 0.0; // the played note, glided, in semitones from F1 (0 before any note)
    float pitchBendSt = 0.0f;
    double modWheel = 0.0;
    double slide = 0.0;
    double pressure = 0.0;
    double freePpq = 0.0;
    std::uint64_t freeSamples = 0;
    std::uint64_t noteSamples = 0;
    std::uint64_t tempoNoteSamples = 0; // noteSamples when the tempo last changed, or 0 for a note begun since
    double tempoNotePpq = 0.0;          // the note's age in quarters there
    double releaseNotePpq = -1.0; // the note time at which the last key was let go (-1 while held)
    double quartersPerSample = 172.0 / 60.0 / 48000.0;
    std::uint32_t noteSeed = 0;

    // The control tick's results, held until the next.
    ModSourceValues sources{};
    std::array<float, kModSlotCount> sends{};
    Params played = Params::defaults();
    ModConfigs liveMods{};
    hba::dsp::LaneClock tickClock{};
    hba::core::ModPlayback<Motion> modPlayback{};
    double envAtkCoef = 0.01, envRelCoef = 0.001;
    double targetInGain = 1.0, targetEnvSensGain = 1.0;
    double targetOutGain = 1.0, targetCeilingGain = 1.0;
    double targetFitCos = 1.0, targetFitSin = 0.0;

    // Persistent lattice coefficient state for exact block-size invariance
    std::uint64_t sampleIndex = 0;
    std::array<dsp::PoleZeroCoefs, kNumStages> coefsL{};
    std::array<dsp::PoleZeroCoefs, kNumStages> coefsR{};
    std::array<double, kNumStages> stageMix{1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
    double activeStageWeight = 7.0;
    hba::dsp::SvfCoefs splitCoefs{};
    double makeupL = 1.0;
    double makeupR = 1.0;
    double prevMakeupL = 1.0;
    double prevMakeupR = 1.0;
    bool snapNewMakeup = false;

    std::uint64_t activeHold = 0;
    TelemetrySnapshot telemetry{};

    void prepare(double sr, int factor) {
        sampleRate = std::max(sr, 22050.0);
        osFactor = (factor == 2 || factor == 4 || factor == 8) ? factor : 4;
        osRate = sampleRate * static_cast<double>(osFactor);
        controlCoef = hba::dsp::onePoleCoef(kControlRateSec, 1.0 / sampleRate);
        stageMorphCoef = hba::dsp::onePoleCoef(kStageMorphSec, 8.0 / sampleRate);
        stageEnableCoef = hba::dsp::onePoleCoef(kStageEnableSec, 1.0 / sampleRate);
        xfadeStep = 1.0 / std::max(1.0, kModeXfadeSec * osRate);

        for (auto& os : wetOs)
            os.prepare(osFactor);
        for (auto& os : dryOs)
            os.prepare(osFactor);
        subOs.prepare(osFactor);
        fmOs.prepare(osFactor);
        subFit.prepare(sampleRate);
        for (auto& r : wetFitRef)
            r.prepare(sampleRate);
        for (auto& r : dryFitRef)
            r.prepare(sampleRate);
        for (auto& lat : lattice)
            lat.prepare(osRate);
        for (auto& lat : xfadeLattice)
            lat.prepare(osRate);
        limiter.prepare(sampleRate);
        specsMade = false;
        splitMemo.forget();
        attackMemo.forget();
        releaseMemo.forget();
        reset();
    }

    // What the filterbank holds of its input: its lattices, oversamplers, splits, delays, limiter and follower.
    void clearAudio() noexcept HBA_NONBLOCKING {
        for (auto& sp : subSplit)
            sp.reset();
        postSideHp.reset();
        for (auto& ap : dryAp)
            ap.reset();
        subFit.reset();
        for (auto& r : wetFitRef)
            r.reset();
        for (auto& r : dryFitRef)
            r.reset();
        for (auto& os : wetOs)
            os.reset();
        for (auto& os : dryOs)
            os.reset();
        subOs.reset();
        fmOs.reset();
        for (auto& lat : lattice)
            lat.reset();
        for (auto& lat : xfadeLattice)
            lat.reset();
        limiter.reset();
        dryOsDelay = {};
        subOsDelay = {};
        msPassDelay = {};
        xfadeMsPassDelay = {};
        xfadeMix = 1.0;
        modeInitialised = false;
        prevMakeupL = 1.0;
        prevMakeupR = 1.0;
        snapNewMakeup = false;
        for (auto& st : smStagesL)
            st.reset();
        for (auto& st : smStagesR)
            st.reset();
        smMakeupL.reset();
        smMakeupR.reset();
        for (auto& se : smStageEnable)
            se.reset();
        envState = 0.0;
        activeHold = 0;
        sampleIndex = 0;
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        for (auto* s : {&morphX, &morphY, &morphZ, &freq, &res, &transform, &drive, &asym, &spread, &mix, &subLock,
                        &subSplitHz, &inputGain, &outputGain, &limitAmt, &ceiling, &fmAmount, &envSensGain})
            s->reset();
        fitTurn.reset();
        noteCount = 0;
        activeNote = -1;
        glideSt = 0.0;
        pitchBendSt = 0.0f;
        modWheel = 0.0;
        slide = 0.0;
        pressure = 0.0;
        freePpq = 0.0;
        freeSamples = 0;
        modPlayback = {};
        noteSamples = tempoNoteSamples = 0;
        tempoNotePpq = 0.0;
        releaseNotePpq = -1.0;
        noteSeed = 0;
        sources = {};
        sends = {};
        fmSinePhase = 0.0;
        splitCoefs = hba::dsp::butterworth(110.0, sampleRate);
        telemetry = {};
    }

    void noteOn(int note) noexcept HBA_NONBLOCKING {
        removeNote(note);
        if (noteCount < kMaxHeldNotes)
            noteStack[static_cast<std::size_t>(noteCount++)] = note;
        else
            noteStack[kMaxHeldNotes - 1] = note;
        activeNote = note;
        noteSamples = tempoNoteSamples = 0;
        tempoNotePpq = 0.0;
        releaseNotePpq = -1.0;
        ++noteSeed;
    }

    void removeNote(int note) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < noteCount; ++i) {
            if (noteStack[static_cast<std::size_t>(i)] == note) {
                for (int j = i; j < noteCount - 1; ++j)
                    noteStack[static_cast<std::size_t>(j)] = noteStack[static_cast<std::size_t>(j + 1)];
                --noteCount;
                break;
            }
        }
    }

    // How old the note is in quarters, each counted at the tempo it was played at.
    double noteQuarters() const noexcept HBA_NONBLOCKING {
        return tempoNotePpq + static_cast<double>(noteSamples - tempoNoteSamples) * quartersPerSample;
    }

    void setTempo(double nextQuartersPerSample) noexcept HBA_NONBLOCKING {
        if (nextQuartersPerSample == quartersPerSample)
            return;
        tempoNotePpq = noteQuarters();
        tempoNoteSamples = noteSamples;
        quartersPerSample = nextQuartersPerSample;
    }

    void noteOff(int note) noexcept HBA_NONBLOCKING {
        const int before = noteCount;
        removeNote(note);
        if (noteCount > 0)
            activeNote = noteStack[static_cast<std::size_t>(noteCount - 1)];
        else if (before > 0)
            releaseNotePpq = noteQuarters(); // the last key let go: an Envelope modulator releases from here
    }

    static double pushDelay2(std::array<double, 2>& d, double x) noexcept HBA_NONBLOCKING {
        const double out = d[1];
        d[1] = d[0];
        d[0] = x;
        return out;
    }

    void processRouted(std::array<dsp::PoleZeroLattice, 2>& lat, std::array<double, 2>& msDel, StereoMode mode,
                       Topology topo, DrivePos dPos, double inL, double inR, double mkL, double mkR, double drive01,
                       double asym01, FoldType foldType, double fmScale, double& outL,
                       double& outR) noexcept HBA_NONBLOCKING {
        if (mode == StereoMode::stereo) {
            std::array<double, 2> io{inL, inR};
            dsp::PoleZeroLattice::processEach<2>({&lat[0], &lat[1]}, io, {&coefsL, &coefsR}, {mkL, mkR}, stageMix,
                                                 activeStageWeight, topo, drive01, asym01, foldType, dPos, fmScale);
            outL = io[0];
            outR = io[1];
        } else if (mode == StereoMode::mid) {
            const double mid = 0.5 * (inL + inR);
            const double side = 0.5 * (inL - inR);
            const double midWet = lat[0].process(mid, coefsL, stageMix, activeStageWeight, topo, mkL, drive01, asym01,
                                                 foldType, dPos, fmScale);
            const double sideDel = pushDelay2(msDel, side);
            outL = midWet + sideDel;
            outR = midWet - sideDel;
        } else {
            const double mid = 0.5 * (inL + inR);
            const double side = 0.5 * (inL - inR);
            const double midDel = pushDelay2(msDel, mid);
            const double sideWet = lat[1].process(side, coefsR, stageMix, activeStageWeight, topo, mkR, drive01, asym01,
                                                  foldType, dPos, fmScale);
            outL = midDel + sideWet;
            outR = midDel - sideWet;
        }
    }

    // The lattice that plays becomes the one that fades out over 10 ms, and a fresh one fades in at the
    // new settings.
    void beginModeFade(Topology topology, DrivePos drivePos, StereoMode stereoMode) noexcept HBA_NONBLOCKING {
        prevTopology = activeTopology;
        prevDrivePos = activeDrivePos;
        prevStereoMode = activeStereoMode;
        prevMakeupL = makeupL;
        prevMakeupR = makeupR;
        xfadeLattice = lattice;
        xfadeMsPassDelay = msPassDelay;
        for (auto& lat : lattice)
            lat.reset();
        msPassDelay = {};
        activeTopology = topology;
        activeDrivePos = drivePos;
        activeStereoMode = stereoMode;
        xfadeMix = 0.0;
        snapNewMakeup = true;
    }

    // The control tick: every source's value now, the modulators run, the routes summed, every destination as it
    // plays. The engine's targets until the next tick.
    void controlTick(const Params& params, const hba::dsp::LaneClock& clock) noexcept HBA_NONBLOCKING {
        auto at = [this](ModSource s) noexcept HBA_NONBLOCKING -> double& {
            return sources[static_cast<std::size_t>(s)];
        };
        at(ModSource::env) = std::clamp(envState, 0.0, 1.0);
        at(ModSource::key) = keySourceValue(kKeyRootMidi + glideSt);
        at(ModSource::bend) = bendSourceValue(static_cast<double>(pitchBendSt));
        at(ModSource::wheel) = modWheel;
        at(ModSource::slide) = slide;
        at(ModSource::pressure) = pressure;
        for (int k = 0; k < kMacroCount; ++k)
            at(macroSource(k)) = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
        double motionPlayed = 0.0;
        liveMods = runModulators(params, routes, curves, clock, sources, motionPlayed, modPlayback);
        played = applySums(params, modSums(routes, sources, sends));
        played[ParamId::motion] = static_cast<float>(motionPlayed);
        tickClock = clock;

        envAtkCoef = attackMemo.of(played[ParamId::envAttack], [this](double ms) noexcept HBA_NONBLOCKING {
            const double attackSec = ms * 0.001 / kFollowerTimeConstants;
            return hba::dsp::onePoleCoef(std::max(1.0e-4, attackSec), 1.0 / sampleRate);
        });
        envRelCoef = releaseMemo.of(played[ParamId::envRelease], [this](double ms) noexcept HBA_NONBLOCKING {
            const double releaseSec = ms * 0.001 / kFollowerTimeConstants;
            return hba::dsp::onePoleCoef(std::max(1.0e-3, releaseSec), 1.0 / sampleRate);
        });
        const auto& fit = fitMemo.of(played[ParamId::fit], [](double degrees) noexcept HBA_NONBLOCKING {
            const double fitRadians = hba::dsp::frac(degrees / 360.0) * hba::dsp::kTwoPi;
            return std::array<double, 2>{std::cos(fitRadians), std::sin(fitRadians)};
        });
        targetFitCos = fit[0];
        targetFitSin = fit[1];
        const auto gain = [](double db) noexcept HBA_NONBLOCKING { return hba::dsp::dbToGain(db); };
        targetInGain = inGainMemo.of(played[ParamId::inputGain], gain);
        targetEnvSensGain = envSensMemo.of(played[ParamId::envSens], gain);
        targetOutGain = outGainMemo.of(played[ParamId::outputGain], gain);
        targetCeilingGain = ceilingMemo.of(played[ParamId::ceiling], gain);
    }

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flush;
        if (numSamples <= 0 || left == nullptr || right == nullptr)
            return;

        const double bpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, 20.0, 400.0) : Transport{}.bpm;
        const double transportPpq = std::isfinite(transport.ppq) ? transport.ppq : freePpq;
        setTempo(bpm / (60.0 * sampleRate));

        const int cubeIdx = params.choice(ParamId::cube);
        const auto topology = static_cast<Topology>(params.choice(ParamId::topology));
        const int activeStages = kStageCounts[static_cast<std::size_t>(params.choice(ParamId::stages))];
        const auto stereoMode = static_cast<StereoMode>(params.choice(ParamId::stereoMode));
        const auto foldType = static_cast<FoldType>(params.choice(ParamId::foldType));
        const auto drivePos = static_cast<DrivePos>(params.choice(ParamId::drivePos));
        const auto fmSource = static_cast<FmSource>(params.choice(ParamId::fmSource));
        const auto envSource = static_cast<EnvSource>(params.choice(ParamId::envSource));
        const double glideSec = static_cast<double>(params[ParamId::glide]) * 0.001 / kFollowerTimeConstants;
        const double glideCoef = glideSec > 1.0e-5 ? hba::dsp::onePoleCoef(glideSec, 1.0 / sampleRate) : 1.0;

        if (!modeInitialised) {
            activeTopology = prevTopology = topology;
            activeDrivePos = prevDrivePos = drivePos;
            activeStereoMode = prevStereoMode = stereoMode;
            xfadeMix = 1.0;
            modeInitialised = true;
        }

        const double targetLimit = params.on(ParamId::limit) ? 1.0 : 0.0;
        const double targetSubLock = params.on(ParamId::subLock) ? 1.0 : 0.0;
        const double glideTarget = activeNote >= 0 ? static_cast<double>(activeNote) - kKeyRootMidi : 0.0;

        double minLimGain = 1.0;
        double inPeakL = 0.0, inPeakR = 0.0, outPeakL = 0.0, outPeakR = 0.0;
        const auto holdSamples = static_cast<std::uint64_t>(kActiveHoldSec * sampleRate);

        for (int n = 0; n < numSamples; ++n) {
            // A new Topology, Drive At or Routing crossfades in from a fresh lattice over 10 ms. One asked for
            // while a crossfade runs waits for its end: the lattice fading out still sounds until then.
            if (xfadeMix >= 1.0 &&
                (topology != activeTopology || drivePos != activeDrivePos || stereoMode != activeStereoMode))
                beginModeFade(topology, drivePos, stereoMode);

            const double ppq = transport.playing ? transportPpq + quartersPerSample * n : freePpq;
            if (!transport.playing)
                freePpq += quartersPerSample;
            else
                freePpq = ppq;
            const double freeSec = static_cast<double>(freeSamples) / sampleRate;
            const double noteSec = static_cast<double>(noteSamples) / sampleRate;
            const double notePpq = noteQuarters();
            ++freeSamples;
            ++noteSamples;

            // The played note glides (a one-pole in semitones) toward the last note held; the first from F1.
            glideSt += glideCoef * (glideTarget - glideSt);

            if ((sampleIndex % kControlInterval) == 0) {
                hba::dsp::LaneClock clock{ppq, notePpq, freeSec, noteSec, releaseNotePpq, noteSeed};
                controlTick(params, clock);
            }

            // A sample that is not a number would stay in the follower and every filter's state: it plays as silence.
            const auto finite = [](float x) noexcept { return std::isfinite(x) ? static_cast<double>(x) : 0.0; };
            const double rawInL = finite(left[n]);
            const double rawInR = finite(right[n]);
            const double scL = (scLeft != nullptr) ? finite(scLeft[n]) : rawInL;
            const double scR = (scRight != nullptr) ? finite(scRight[n]) : rawInR;

            const double sInGain = inputGain.step(targetInGain, controlCoef);
            const double sEnvSens = envSensGain.step(targetEnvSensGain, controlCoef);

            const double detL = (envSource == EnvSource::sidechain && scLeft != nullptr) ? scL : (rawInL * sInGain);
            const double detR = (envSource == EnvSource::sidechain && scRight != nullptr) ? scR : (rawInR * sInGain);
            const double detMag = std::max(std::abs(detL), std::abs(detR)) * sEnvSens;
            const double detSat = detMag / (1.0 + detMag * 0.65); // soft knee into [0..1.5]
            const double envTarget = std::clamp(detSat, 0.0, 1.0);
            envState += (envTarget > envState ? envAtkCoef : envRelCoef) * (envTarget - envState);

            fitTurn.step(targetFitCos, targetFitSin, controlCoef);
            const double cFit = fitTurn.cosine, sFit = fitTurn.sine;

            const auto target = [this](ParamId id) noexcept HBA_NONBLOCKING { return static_cast<double>(played[id]); };
            const double sX = morphX.step(target(ParamId::morphX), controlCoef);
            const double sY = morphY.step(target(ParamId::morphY), controlCoef);
            const double sZ = morphZ.step(target(ParamId::morphZ), controlCoef);
            const double sFreq = freq.step(target(ParamId::freq), controlCoef);
            const double sRes = res.step(target(ParamId::res), controlCoef);
            const double sXform = transform.step(target(ParamId::transform), controlCoef);
            const double sDrive = drive.step(target(ParamId::drive), controlCoef);
            const double sAsym = asym.step(target(ParamId::asym), controlCoef);
            const double sSpread = spread.step(target(ParamId::spread), controlCoef);
            const double sMix = mix.step(target(ParamId::mix), controlCoef);
            const double sSubLock = subLock.step(targetSubLock, controlCoef);
            const double sSubHz = subSplitHz.step(target(ParamId::subSplit), controlCoef);
            const double sOutGain = outputGain.step(targetOutGain, controlCoef);
            const double sLimit = limitAmt.step(targetLimit, controlCoef);
            const double sCeiling = ceiling.step(targetCeilingGain, controlCoef);
            const double sFm = fmAmount.step(target(ParamId::fmAmount), controlCoef);

            // Smooth per-stage enable masks for click-free 4P/8P/12P/14P switching.
            double weightSum = 0.0;
            for (int s = 0; s < kNumStages; ++s) {
                const auto idx = static_cast<std::size_t>(s);
                const double targetOn = (s < activeStages) ? 1.0 : 0.0;
                stageMix[idx] = smStageEnable[idx].step(targetOn, stageEnableCoef);
                weightSum += stageMix[idx];
            }
            activeStageWeight = std::max(weightSum, 1.0);

            if ((sampleIndex % kControlInterval) == 0 || snapNewMakeup) {
                const float stereoSt = static_cast<float>(sSpread * 5.0);
                const int topoIdx = static_cast<int>(activeTopology);
                if (preparedCube != cubeIdx) {
                    cube.prepare(cubeIdx, &imprint);
                    preparedCube = cubeIdx;
                    resolvedMade = false;
                }
                const std::array<float, 7> resolveAt{static_cast<float>(sX),
                                                     static_cast<float>(sY),
                                                     static_cast<float>(sZ),
                                                     static_cast<float>(sFreq),
                                                     static_cast<float>(sRes),
                                                     static_cast<float>(sXform),
                                                     -stereoSt};
                const ResolveKey key{std::bit_cast<std::array<std::uint32_t, 7>>(resolveAt), activeStages, topoIdx};
                if (!resolvedMade || key != resolvedFor) {
                    resolvedL =
                        cube.resolve(resolveAt[0], resolveAt[1], resolveAt[2], resolveAt[3], resolveAt[4], resolveAt[5],
                                     resolveAt[6], activeStages, topoIdx, stereoSt == 0.0f ? nullptr : &resolvedR);
                    resolvedFor = key;
                    resolvedMade = true;
                }
                const auto& latL = resolvedL;
                const auto& latR = stereoSt == 0.0f ? resolvedL : resolvedR;

                if (snapNewMakeup) {
                    smMakeupL.reset();
                    smMakeupR.reset();
                    snapNewMakeup = false;
                }
                makeupL = smMakeupL.step(static_cast<double>(latL.makeupLinear), stageMorphCoef);
                makeupR = smMakeupR.step(static_cast<double>(latR.makeupLinear), stageMorphCoef);

                for (std::size_t s = 0; s < kNumStages; ++s) {
                    const auto smooth = [this](SmoothStage& st, const SectionSpec& to,
                                               const SmoothStage* twin) noexcept HBA_NONBLOCKING {
                        return SectionSpec{
                            st.logPoleHz.step(to.poleHz, stageMorphCoef, twin ? &twin->logPoleHz : nullptr),
                            st.logPoleQ.step(to.poleQ, stageMorphCoef, twin ? &twin->logPoleQ : nullptr),
                            st.logZeroHz.step(to.zeroHz, stageMorphCoef, twin ? &twin->logZeroHz : nullptr),
                            st.logZeroQ.step(to.zeroQ, stageMorphCoef, twin ? &twin->logZeroQ : nullptr),
                        };
                    };
                    const SectionSpec specLeft = smooth(smStagesL[s], latL.stages[s], nullptr);
                    const SectionSpec specRight = smooth(smStagesR[s], latR.stages[s], &smStagesL[s]);
                    if (!specsMade || !dsp::sameBits(specLeft, specL[s]))
                        coefsL[s] = dsp::PoleZeroCoefs::make(specLeft, osRate);
                    if (dsp::sameBits(specRight, specLeft))
                        coefsR[s] = coefsL[s];
                    else if (!specsMade || !dsp::sameBits(specRight, specR[s]))
                        coefsR[s] = dsp::PoleZeroCoefs::make(specRight, osRate);
                    specL[s] = specLeft;
                    specR[s] = specRight;
                }
                specsMade = true;
                splitCoefs = splitMemo.of(sSubHz, [this](double hz) noexcept HBA_NONBLOCKING {
                    return hba::dsp::butterworth(hz, sampleRate);
                });
            }
            ++sampleIndex;

            const double inL = rawInL * sInGain;
            const double inR = rawInR * sInGain;
            inPeakL = std::max(inPeakL, std::abs(inL));
            inPeakR = std::max(inPeakR, std::abs(inR));
            if (std::max(std::abs(rawInL), std::abs(rawInR)) > kActiveFloor)
                activeHold = holdSamples;
            else if (activeHold > 0)
                --activeHold;

            // Exact LR4 Sub Lock split: LR4_LP goes to mono sub (+ Hilbert Fit),
            // LR4_HP feeds the oversampled lattice (suppressing sub-band drive IM by 24 dB/oct).
            double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
            subSplit[0].process(splitCoefs, inL, loL, hiL);
            subSplit[1].process(splitCoefs, inR, loR, hiR);

            const double feedL = (1.0 - sSubLock) * inL + sSubLock * hiL;
            const double feedR = (1.0 - sSubLock) * inR + sSubLock * hiR;
            const double subMono = sSubLock * subFit.processCosSin(0.5 * (loL + loR), cFit, sFit);

            // Audio-rate FM input signal (mono mix of Input or Sidechain; Pitch Sine generated directly at osRate).
            const double fmBase =
                (fmSource == FmSource::sidechain && scLeft != nullptr) ? 0.5 * (scL + scR) : 0.5 * (inL + inR);

            std::array<float, hba::dsp::kMaxOversampling> bufWL{}, bufWR{}, bufDL{}, bufDR{}, bufSub{}, bufFm{};
            wetOs[0].up(static_cast<float>(feedL), bufWL.data());
            wetOs[1].up(static_cast<float>(feedR), bufWR.data());
            dryOs[0].up(static_cast<float>(rawInL), bufDL.data());
            dryOs[1].up(static_cast<float>(rawInR), bufDR.data());
            subOs.up(static_cast<float>(subMono), bufSub.data());
            if (sFm > 1.0e-4 && fmSource != FmSource::pitchSine)
                fmOs.up(static_cast<float>(fmBase), bufFm.data());

            const double fmOctDepth = sFm * 2.2;
            const double fmOscInc = (sFm > 1.0e-4 && fmSource == FmSource::pitchSine)
                                        ? std::clamp(kRootHz * std::exp2(sFreq / 12.0), 20.0, 0.35 * osRate) / osRate
                                        : 0.0;

            for (int k = 0; k < osFactor; ++k) {
                const auto idx = static_cast<std::size_t>(k);
                double fmScale = 1.0;
                if (sFm > 1.0e-4) {
                    double fmSig = 0.0;
                    if (fmSource == FmSource::pitchSine) {
                        fmSig = std::sin(hba::dsp::kTwoPi * fmSinePhase);
                        fmSinePhase = hba::dsp::frac(fmSinePhase + fmOscInc);
                    } else {
                        fmSig = std::clamp(static_cast<double>(bufFm[idx]), -1.5, 1.5);
                    }
                    fmScale = std::exp2(std::clamp(fmSig * fmOctDepth, -2.5, 2.5));
                }

                const double osInL = static_cast<double>(bufWL[idx]);
                const double osInR = static_cast<double>(bufWR[idx]);
                double wL = 0.0, wR = 0.0;
                processRouted(lattice, msPassDelay, activeStereoMode, activeTopology, activeDrivePos, osInL, osInR,
                              makeupL, makeupR, sDrive, sAsym, foldType, fmScale, wL, wR);

                if (xfadeMix < 1.0) {
                    double oldL = 0.0, oldR = 0.0;
                    processRouted(xfadeLattice, xfadeMsPassDelay, prevStereoMode, prevTopology, prevDrivePos, osInL,
                                  osInR, prevMakeupL, prevMakeupR, sDrive, sAsym, foldType, fmScale, oldL, oldR);
                    // The two play nearly the same signal, so their gains add to one: at equal power they would
                    // add up to 3 dB halfway.
                    const double gNew = 0.5 - 0.5 * std::cos(hba::dsp::kPi * xfadeMix);
                    const double gOld = 1.0 - gNew;
                    wL = gNew * wL + gOld * oldL;
                    wR = gNew * wR + gOld * oldR;
                    xfadeMix = std::min(1.0, xfadeMix + xfadeStep);
                }

                bufWL[idx] = static_cast<float>(wL);
                bufWR[idx] = static_cast<float>(wR);
                // Align dry L/R and sub to exact 2-oversampled-sample lattice/ADAA2 latency.
                bufDL[idx] = static_cast<float>(pushDelay2(dryOsDelay[0], static_cast<double>(bufDL[idx])));
                bufDR[idx] = static_cast<float>(pushDelay2(dryOsDelay[1], static_cast<double>(bufDR[idx])));
                bufSub[idx] = static_cast<float>(pushDelay2(subOsDelay, static_cast<double>(bufSub[idx])));
            }

            const double rawWetL = static_cast<double>(wetOs[0].down(bufWL.data()));
            const double rawWetR = static_cast<double>(wetOs[1].down(bufWR.data()));
            // Keep Mid unfiltered at subSplit so Sub(LR4_LP) + WetMid(LR4_HP) sums to an exact
            // 0.00 dB flat LR4 allpass, while high-passing Side below subSplit for strict mono sub!
            const double wetMid = 0.5 * (rawWetL + rawWetR);
            const double wetSideClean = postSideHp.process(splitCoefs, 0.5 * (rawWetL - rawWetR));
            const double refWetL = wetFitRef[0].processReference(wetMid + wetSideClean);
            const double refWetR = wetFitRef[1].processReference(wetMid - wetSideClean);
            const double wetL = (1.0 - sSubLock) * rawWetL + sSubLock * refWetL;
            const double wetR = (1.0 - sSubLock) * rawWetR + sSubLock * refWetR;

            const double rawDryL = static_cast<double>(dryOs[0].down(bufDL.data()));
            const double rawDryR = static_cast<double>(dryOs[1].down(bufDR.data()));
            const double refDryL = dryFitRef[0].processReference(dryAp[0].process(splitCoefs, rawDryL));
            const double refDryR = dryFitRef[1].processReference(dryAp[1].process(splitCoefs, rawDryR));
            const double dryL = (1.0 - sSubLock) * rawDryL + sSubLock * refDryL;
            const double dryR = (1.0 - sSubLock) * rawDryR + sSubLock * refDryR;

            const double alignedSub = static_cast<double>(subOs.down(bufSub.data()));

            double outL = ((wetL + alignedSub) * sOutGain) * sMix + dryL * (1.0 - sMix);
            double outR = ((wetR + alignedSub) * sOutGain) * sMix + dryR * (1.0 - sMix);

            limiter.process(outL, outR, sCeiling, sLimit);
            minLimGain = std::min(minLimGain, limiter.gain());

            // Decoupled safety clipper: respects Ceiling when Limit = ON, provides transparent
            // +6 dBFS linear headroom (hard cap +12 dBFS) when Limit = OFF.
            const double clipKnee = sLimit * std::min(sCeiling, 0.98) + (1.0 - sLimit) * 2.0;
            const double clipCeil =
                sLimit * std::min(std::max(sCeiling * 1.02, clipKnee + 1.0e-3), 1.0) + (1.0 - sLimit) * 4.0;
            hba::dsp::softClipLinked(outL, outR, clipKnee, clipCeil);

            left[n] = static_cast<float>(outL);
            right[n] = static_cast<float>(outR);
            outPeakL = std::max(outPeakL, std::abs(outL));
            outPeakR = std::max(outPeakR, std::abs(outR));

            if (n == numSamples - 1)
                report(sX, sY, sZ, sFreq, sRes, sXform, sDrive, sAsym, sSpread, sMix, sSubHz);
        }
        telemetry.gainReductionDb =
            static_cast<float>(std::max(0.0, -hba::dsp::gainToDb(std::max(minLimGain, 1.0e-6))));
        telemetry.inPeakL = static_cast<float>(inPeakL);
        telemetry.inPeakR = static_cast<float>(inPeakR);
        telemetry.outPeakL = static_cast<float>(outPeakL);
        telemetry.outPeakR = static_cast<float>(outPeakR);
    }

    // What the block played, at its last sample: the targets of the last control tick, with the smoothed value
    // where the engine smooths one.
    void report(double sX, double sY, double sZ, double sFreq, double sRes, double sXform, double sDrive, double sAsym,
                double sSpread, double sMix, double sSubHz) noexcept HBA_NONBLOCKING {
        auto& t = telemetry;
        t.sampleRate = static_cast<float>(sampleRate);
        t.oversampling = osFactor;
        t.active = activeHold > 0 || noteCount > 0;
        t.note = activeNote;
        t.noteHeld = noteCount > 0;
        t.envLevel = static_cast<float>(envState);
        for (std::size_t i = 0; i < t.played.size(); ++i) {
            const auto id = static_cast<ParamId>(i);
            const auto dest = modDestFor(id);
            const double value = static_cast<double>(played[id]);
            t.played[i] = static_cast<float>(dest ? hba::core::displayValue(modDestInfo(*dest), value) : value);
        }
        const auto put = [&t](ParamId id, double v) noexcept HBA_NONBLOCKING {
            t.played[static_cast<std::size_t>(id)] = static_cast<float>(v);
        };
        put(ParamId::morphX, sX);
        put(ParamId::morphY, sY);
        put(ParamId::morphZ, sZ);
        put(ParamId::freq, sFreq);
        put(ParamId::res, sRes);
        put(ParamId::transform, sXform);
        put(ParamId::drive, sDrive);
        put(ParamId::asym, sAsym);
        put(ParamId::spread, sSpread);
        put(ParamId::mix, sMix);
        put(ParamId::subSplit, sSubHz);
        put(ParamId::fmAmount, fmAmount.value());
        put(ParamId::inputGain, hba::dsp::gainToDb(std::max(inputGain.value(), 1.0e-6)));
        put(ParamId::outputGain, hba::dsp::gainToDb(std::max(outputGain.value(), 1.0e-6)));
        put(ParamId::ceiling, hba::dsp::gainToDb(std::max(ceiling.value(), 1.0e-6)));
        put(ParamId::envSens, hba::dsp::gainToDb(std::max(envSensGain.value(), 1.0e-6)));
        // Fit is the angle of the pair that plays, wrapped as the parameter wraps, onto [0, 360): an angle a hair
        // under 360 that rounds to it reads as 0.
        const auto& fitInfo = modDestInfo(*modDestFor(ParamId::fit));
        const double fit =
            hba::core::displayValue(fitInfo, std::atan2(fitTurn.sine, fitTurn.cosine) * (180.0 / hba::dsp::kPi));
        put(ParamId::fit, static_cast<float>(fit) < static_cast<float>(fitInfo.max) ? fit : fitInfo.min);
        for (std::size_t s = 0; s < t.source.size(); ++s)
            t.source[s] = static_cast<float>(sources[s]);
        t.route = sends;
        for (int m = 0; m < kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(liveMods, m);
            t.modTime[mi] = time;
            t.modPhase[mi] = static_cast<float>(hba::dsp::resolveLanePhase(liveMods, m, tickClock));
            t.modValue[mi] = static_cast<float>(sources[static_cast<std::size_t>(modulatorSource(m))]);
            t.modClock[mi] = time.mode == ModMode::freeRun      ? tickClock.freeSec
                             : time.mode == ModMode::freeRetrig ? tickClock.noteSec
                             : time.mode == ModMode::sync       ? tickClock.hostPpq
                                                                : tickClock.notePpq;
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int oversamplingFactor) { impl_->prepare(sampleRate, oversamplingFactor); }

void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }
void Engine::setImprint(const ImprintData& imprint) noexcept HBA_NONBLOCKING {
    impl_->imprint = imprint;
    if (impl_->preparedCube == kNumCubes - 1)
        impl_->preparedCube = -1;
}
void Engine::noteOn(int midiNote) noexcept HBA_NONBLOCKING { impl_->noteOn(midiNote); }
void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING { impl_->noteOff(midiNote); }
void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING { impl_->pitchBendSt = semitones; }
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->modWheel = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->slide = std::clamp(2.0 * static_cast<double>(norm01) - 1.0, -1.0, 1.0);
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->pressure = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    if (impl_->noteCount > 0)
        impl_->releaseNotePpq = impl_->noteQuarters();
    impl_->noteCount = 0;
    // As when the last key is let go: Key stays on the last note (a host's all-notes-off at stop must not drop a
    // tracking preset's poles to F1).
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples, scLeft, scRight);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    // Limiter lookahead + HIIR up/down round trip + the lattice's fixed oversampled delay (dry path matches it).
    const double osLatency =
        impl_->wetOs[0].latencyExact() +
        static_cast<double>(dsp::PoleZeroLattice::kFixedOsLatency) / static_cast<double>(impl_->osFactor);
    return impl_->limiter.latency() + static_cast<int>(std::lround(osLatency));
}
int Engine::oversamplingFactor() const noexcept HBA_NONBLOCKING { return impl_->osFactor; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sampleRate; }
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

namespace {

constexpr double kTailFloor = 3.1622776601683795e-5; // -90 dBFS
// Each ring below is read from its slowest pole alone: this covers the rest.
constexpr double kTailMargin = 1.25;
constexpr double kTailGuardSeconds = 0.1;
// The lowest pole of the sub lock's phase rotator (hba::dsp::PhaseRotator), and the lattice's and the shapers' DC
// blockers' corner (pf/response.h).
constexpr double kRotatorLowestHz = 5.329948;
constexpr double kDcBlockerHz = 10.0;

// From `amplitude` down to -90 dBFS on a decay of time constant tau, through `stages` like it in a row: their
// envelope is t^(n-1) e^(-t / tau), under the floor by tau (L + (n - 1) ln 2L), L the depth in nepers (over 10).
double ringSeconds(double tau, double amplitude, int stages) noexcept {
    if (!(tau > 0.0))
        return 0.0;
    const double depth = std::log(std::max(amplitude, 1.0) / kTailFloor);
    return tau * (depth + static_cast<double>(stages - 1) * std::log(2.0 * depth));
}

// A pole pair's time constant, 2Q / w (a one-pole's at Q 0.5), with w as the bilinear transform plays it: slower than
// the analogue's toward Nyquist.
double poleTau(double q, double hz, double rate) noexcept {
    return 2.0 * q / (rate * std::sin(hba::dsp::kTwoPi * std::clamp(hz, 1.0, 0.45 * rate) / rate));
}

// Two values a parameter can take at the routes' extremes, or one where nothing moves it.
struct Span {
    std::array<double, 2> at{};
    int count = 1;
};

} // namespace

// The lattice's FM moves every pole up and down about where it sits, and a pole's decay per second goes with its
// frequency, so it rings no longer for it: the tail is read without FM.
double Engine::tailSeconds(const Params& params, const ModRoutes& routes, const ImprintData& imprint) const noexcept {
    const auto [low, high] = Matrix::ends(params, routes);
    const auto span = [&low, &high](ParamId id) noexcept {
        const auto a = static_cast<double>(low[id]), b = static_cast<double>(high[id]);
        return Span{{a, b}, b > a ? 2 : 1};
    };
    const double sr = impl_->sampleRate, osRate = impl_->osRate;
    // A full-scale input at the most Input gives it, and what Output adds after.
    const double fed = hba::dsp::dbToGain(static_cast<double>(high[ParamId::inputGain]));
    const double out = hba::dsp::dbToGain(static_cast<double>(high[ParamId::outputGain]));

    const auto topology = static_cast<Topology>(params.choice(ParamId::topology));
    const int sections = kStageCounts[static_cast<std::size_t>(params.choice(ParamId::stages))];
    response::LatticeSetting setting;
    setting.topology = topology;
    setting.drivePos = static_cast<DrivePos>(params.choice(ParamId::drivePos));
    setting.foldType = static_cast<FoldType>(params.choice(ParamId::foldType));
    setting.stages = sections;

    // Every pole as low and as sharp as the routes take it: the lowest Freq, the highest Resonance, both channels'
    // Spread, and the morph's corners (a section's frequency and Q interpolate log-linearly between the cube's
    // corners, so its 2Q / w is longest at one of them).
    const Span mx = span(ParamId::morphX), my = span(ParamId::morphY), mz = span(ParamId::morphZ);
    const Span xform = span(ParamId::transform), drive = span(ParamId::drive), asym = span(ParamId::asym);
    const double spreadSt = 5.0 * std::max(std::abs(static_cast<double>(low[ParamId::spread])),
                                           std::abs(static_cast<double>(high[ParamId::spread])));
    const float freqLow = low[ParamId::freq];
    const float resHigh = high[ParamId::res];

    // The lattice's response is its sections' times its drive's (response::latticeResponse), so of the reaches of
    // Drive and Asym it is loudest at `hz` through the one whose drive response is largest there: read at that one
    // alone.
    const auto loudestAt = [&](double hz) noexcept {
        response::LatticeSetting loudest = setting;
        double most = -1.0;
        for (int d = 0; d < drive.count; ++d)
            for (int a = 0; a < asym.count; ++a) {
                response::LatticeSetting at = setting;
                at.drive = std::clamp(drive.at[static_cast<std::size_t>(d)], 0.0, 1.0);
                at.asym = std::clamp(asym.at[static_cast<std::size_t>(a)], 0.0, 1.0);
                if (drive.count * asym.count == 1)
                    return at;
                const double lift = std::abs(response::driveResponse(
                    at.foldType, response::shaperDrive(at.drive, at.topology, at.drivePos), at.asym, hz, osRate));
                if (lift > most) {
                    most = lift;
                    loudest = at;
                }
            }
        return loudest;
    };
    // A resonance peaks on its pole; the grid finds the broad rises between.
    constexpr int kGrid = 16;
    std::array<double, kGrid> gridHz{};
    std::array<response::LatticeSetting, kGrid> gridSetting{};
    for (std::size_t g = 0; g < gridHz.size(); ++g) {
        gridHz[g] = 20.0 * std::pow(1000.0, static_cast<double>(g) / 15.0);
        gridSetting[g] = loudestAt(gridHz[g]);
    }

    std::array<double, kNumStages> tau{};
    double gain = 0.0; // the lattice's highest small-signal gain: the most a ring can start from
    const auto ring = [&](const ResolvedLattice& lattice) noexcept {
        const response::LatticeResponse heard(lattice, osRate);
        for (std::size_t s = 0; s < static_cast<std::size_t>(sections); ++s) {
            const SectionSpec& section = lattice.stages[s];
            const double hz = static_cast<double>(section.poleHz);
            tau[s] = std::max(tau[s], poleTau(std::clamp(static_cast<double>(section.poleQ), 0.5, 45.0), hz, osRate));
            gain = std::max(gain, std::abs(heard.at(loudestAt(hz), hz)));
        }
        for (std::size_t g = 0; g < gridHz.size(); ++g)
            gain = std::max(gain, std::abs(heard.at(gridSetting[g], gridHz[g])));
    };
    PreparedCube cube;
    cube.prepare(params.choice(ParamId::cube), &imprint);
    for (int i = 0; i < mx.count; ++i)
        for (int j = 0; j < my.count; ++j)
            for (int k = 0; k < mz.count; ++k)
                for (int t = 0; t < xform.count; ++t) {
                    // Spread moves the two channels' poles apart; without it they are the same lattice.
                    ResolvedLattice left;
                    const ResolvedLattice right =
                        cube.resolve(static_cast<float>(mx.at[static_cast<std::size_t>(i)]),
                                     static_cast<float>(my.at[static_cast<std::size_t>(j)]),
                                     static_cast<float>(mz.at[static_cast<std::size_t>(k)]), freqLow, resHigh,
                                     static_cast<float>(xform.at[static_cast<std::size_t>(t)]),
                                     static_cast<float>(spreadSt), sections, static_cast<int>(topology), &left);
                    ring(left);
                    if (spreadSt > 0.0)
                        ring(right);
                }

    // Sections in a row that ring nearly as long as the longest pile their rings up (Parallel sets them side by side).
    const double tauMax = *std::max_element(tau.begin(), tau.end());
    int alike = 0;
    for (const double sectionTau : tau)
        alike += sectionTau >= 0.5 * tauMax ? 1 : 0;
    const int inARow = topology == Topology::parallel ? 1 : std::max(alike, 1);

    const double wet = fed * gain * out;
    double rings = 0.0;
    if (static_cast<double>(high[ParamId::mix]) > 0.0)
        rings += ringSeconds(tauMax, wet, inARow) + ringSeconds(poleTau(0.5, kDcBlockerHz, osRate), wet, 2);
    if (params.on(ParamId::subLock)) {
        // The split's LR4 (the sub's low-pass, the side's high-pass, the dry's all-pass) and the rotator, after the
        // lattice or beside it.
        const double split = std::clamp(static_cast<double>(low[ParamId::subSplit]), 40.0, 250.0);
        const double level = std::max(wet, fed * out);
        rings += ringSeconds(poleTau(hba::dsp::kButterworthQ, split, sr), level, 2) +
                 ringSeconds(poleTau(0.5, kRotatorLowestHz, sr), 2.0 * level, 1);
    }
    return static_cast<double>(latencySamples()) / sr + kTailMargin * rings + kTailGuardSeconds;
}

} // namespace pf
