// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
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
#include <hba/dsp/sample_exchange.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace rc {

namespace {

constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kPi = 3.14159265358979323846;

// Exact equal-tempered frequency ratios (2^(semi/12)) precomputed so chord carrier needs zero exp2 per sample.
constexpr double kRatioMaj2 = 1.1224620483093730;   // +2
constexpr double kRatioMin3 = 1.1892071150027211;   // +3
constexpr double kRatioMaj3 = 1.2599210498948732;   // +4
constexpr double kRatioPerf5 = 1.4983070768766815;  // +7
constexpr double kRatioMin7 = 1.7817974362806785;   // +10
constexpr double kRatioOct = 2.0;                   // +12
constexpr double kRatioOctDet = 2.0046260582376450; // +12.04 (gentle stereo shimmer)

enum class ActiveSource : std::uint8_t { kit = 0, live = 1, sample = 2 };

struct GrainVoice {
    bool active = false;
    ActiveSource source = ActiveSource::kit;
    bool reverse = false;
    bool windowed = false;
    int kitIndex = 0;
    int slot = 0;       // the captured hit it plays
    int formerSlot = 0; // the one it played before that
    double taken = 1.0; // how far it has gone from the one to the other
    bool ends = false;  // the other has not come in as far as the grain has: it fades out
    double pos = 0.0;
    double step = 1.0;
    double envPos = 0.0;
    double envLen = 1000.0;
    double gain = 1.0;
    double panL = 1.0;
    double panR = 1.0;
    double fusionAtLaunch = 0.0;
};

double carrierSampleMono(CarrierTone tone, double rad, double instHz, double sampleRate,
                         const std::array<float, 8>& imprint) noexcept HBA_NONBLOCKING {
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
    case CarrierTone::matched: {
        // 8-harmonic additive carrier weighted by the captured/loaded transient's extracted spectral imprint.
        const double nyq = 0.42 * sampleRate;
        double sum = 0.0;
        double weightSq = 0.0;
        for (int k = 1; k <= 8; ++k) {
            const double w = static_cast<double>(imprint[static_cast<std::size_t>(k - 1)]);
            weightSq += w * w;
            const double fh = static_cast<double>(k) * instHz;
            if (fh >= nyq || w < 1.0e-4)
                continue;
            const double roll = std::clamp((nyq - fh) / (0.12 * nyq), 0.0, 1.0);
            sum += (w * roll) * std::sin(static_cast<double>(k) * rad);
        }
        const double norm = 0.88 / std::sqrt(std::max(weightSq, 0.20));
        return sum * norm;
    }
    }
    return std::sin(rad);
}

void carrierSampleStereo(CarrierTone tone, ChordMode chord, double rad, double instHz, double sampleRate,
                         const std::array<float, 8>& imprint, double& outL, double& outR) noexcept HBA_NONBLOCKING {
    if (chord == ChordMode::mono) {
        const double c = carrierSampleMono(tone, rad, instHz, sampleRate, imprint);
        outL = c;
        outR = c;
        return;
    }

    const double root = carrierSampleMono(tone, rad, instHz, sampleRate, imprint);
    constexpr double kHalfPi = 1.57079632679489661923;
    switch (chord) {
    case ChordMode::octave: {
        // Quadrature stereo octave (+pi/2 phase on R): lush stereo width with zero mono cancellation.
        const double hiL = carrierSampleMono(tone, rad * kRatioOct, instHz * kRatioOct, sampleRate, imprint);
        const double hiR =
            carrierSampleMono(tone, rad * kRatioOctDet + kHalfPi, instHz * kRatioOctDet, sampleRate, imprint);
        outL = 0.68 * root + 0.68 * hiL;
        outR = 0.68 * root + 0.68 * hiR;
        return;
    }
    case ChordMode::fifth: {
        const double v5 = carrierSampleMono(tone, rad * kRatioPerf5, instHz * kRatioPerf5, sampleRate, imprint);
        const double v8 = carrierSampleMono(tone, rad * kRatioOct, instHz * kRatioOct, sampleRate, imprint);
        outL = 0.62 * root + 0.72 * v5 + 0.14 * v8;
        outR = 0.62 * root + 0.14 * v5 + 0.72 * v8;
        return;
    }
    case ChordMode::minor: {
        const double v3 = carrierSampleMono(tone, rad * kRatioMin3, instHz * kRatioMin3, sampleRate, imprint);
        const double v5 = carrierSampleMono(tone, rad * kRatioPerf5, instHz * kRatioPerf5, sampleRate, imprint);
        outL = 0.58 * root + 0.72 * v3 + 0.12 * v5;
        outR = 0.58 * root + 0.12 * v3 + 0.72 * v5;
        return;
    }
    case ChordMode::major: {
        const double v3 = carrierSampleMono(tone, rad * kRatioMaj3, instHz * kRatioMaj3, sampleRate, imprint);
        const double v5 = carrierSampleMono(tone, rad * kRatioPerf5, instHz * kRatioPerf5, sampleRate, imprint);
        outL = 0.58 * root + 0.72 * v3 + 0.12 * v5;
        outR = 0.58 * root + 0.12 * v3 + 0.72 * v5;
        return;
    }
    case ChordMode::min7: {
        const double v3 = carrierSampleMono(tone, rad * kRatioMin3, instHz * kRatioMin3, sampleRate, imprint);
        const double v5 = carrierSampleMono(tone, rad * kRatioPerf5, instHz * kRatioPerf5, sampleRate, imprint);
        const double v7L = carrierSampleMono(tone, rad * kRatioMin7, instHz * kRatioMin7, sampleRate, imprint);
        const double v7R =
            carrierSampleMono(tone, rad * kRatioMin7 + kHalfPi, instHz * kRatioMin7, sampleRate, imprint);
        outL = 0.50 * root + 0.64 * v3 + 0.10 * v5 + 0.44 * v7L;
        outR = 0.50 * root + 0.10 * v3 + 0.64 * v5 + 0.44 * v7R;
        return;
    }
    case ChordMode::sus2: {
        const double v2 = carrierSampleMono(tone, rad * kRatioMaj2, instHz * kRatioMaj2, sampleRate, imprint);
        const double v5 = carrierSampleMono(tone, rad * kRatioPerf5, instHz * kRatioPerf5, sampleRate, imprint);
        const double v8L = carrierSampleMono(tone, rad * kRatioOct, instHz * kRatioOct, sampleRate, imprint);
        const double v8R =
            carrierSampleMono(tone, rad * kRatioOctDet + kHalfPi, instHz * kRatioOctDet, sampleRate, imprint);
        outL = 0.52 * root + 0.64 * v2 + 0.12 * v5 + 0.42 * v8L;
        outR = 0.52 * root + 0.12 * v2 + 0.64 * v5 + 0.42 * v8R;
        return;
    }
    case ChordMode::mono:
        break;
    }
    outL = root;
    outR = root;
}

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int maxBlockSize = 512;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    hba::dsp::LaneClock tickClock{};
    hba::core::ModPlayback<Motion> modPlayback{};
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

    hba::dsp::HeldKeys noteStack{};
    bool noteHeld = false;
    int activeMidiNote = 41;
    bool midiTriggerPending = false;
    bool midiFirstNoteSnap = false;
    bool useMidiTarget = false;
    double midiTargetNote = 41.0;
    double smoothTargetNote = 41.0;
    bool startOnTargetNote = true;
    float lastParamTargetNote = 41.0f;
    float pitchBendSemitones = 0.0f;
    float modWheel = 0.0f;
    float timbre = 0.5f;
    float aftertouch = 0.0f;

    hba::dsp::BallisticSolver solver{};
    TransientKit kit{};
    CaptureRing capture{};
    SpaceStage space{};

    // Bidirectional wait-free SampleExchange:
    //   userSampleExchange: message thread -> audio thread (dropped/loaded sample)
    //   frozenRestoreExchange: message thread -> audio thread (session-restored frozen live capture)
    //   liveSnapshotExchange: audio thread -> message thread (pre-allocated slots for Pin Live / Freeze save)
    std::mutex sampleWriteMutex;
    mutable std::mutex snapshotReadMutex;
    hba::dsp::SampleExchange<UserSample> userSampleExchange{};
    hba::dsp::SampleExchange<UserSample> frozenRestoreExchange{};
    hba::dsp::SampleExchange<UserSample> liveSnapshotExchange{};
    std::atomic<bool> hasLiveSnapshot{false};
    std::atomic<std::uint32_t> liveHitVersion{0};
    std::atomic<int> requestedHitSlot{-1};
    std::atomic<std::uint32_t> hitSlotReqSeq{0};
    std::uint32_t hitSlotSeenSeq = 0;
    std::atomic<std::uint32_t> auditionReqSeq{0};
    std::uint32_t auditionSeenSeq = 0;

    std::array<GrainVoice, 16> voices{};
    int nextVoice = 0;
    bool midiSustaining = false;
    bool gated = false; // a key, Fire or Latch started the phrase that plays
    double sustainPhase = 0.0;
    int sustainLastInt = -1;
    double currentInstHz = 11.6;
    double currentFusion = 0.0;
    double smoothDynGain = 1.0;
    double ringEnv = 0.0;
    double ringTargetHz = 87.307;
    int snapHoldFrames = 0;
    int auditionHoldFrames = 0;
    double lastLandingErrMs = 0.0;
    double lastSubCorr = 1.0;

    bool prevFireParam = false;
    bool prevLatchParam = false;
    bool prevInAutoWindow = false;
    double prevCyclePos = 0.0;
    double freePpq = 0.0;

    // What the reported tail counts of the phrases: the tempo now, and what is left of the one playing.
    std::atomic<double> tempoNow{static_cast<double>(spec(ParamId::internalBpm).def)};
    std::atomic<double> phraseLeftSeconds{0.0};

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

    // Control-rate cached coefficients & gains (avoids per-sample exp/pow/cos/sin/tanh).
    double cachedGlideMs = -1.0;
    double cachedGlideAlpha = 1.0;
    double cachedSatAmt = -1.0;
    double cachedSatDrv = 1.0;
    double cachedSatComp = 1.0;
    double cachedSatWet = 0.0;
    double cachedSpaceMix = -1.0;
    double cachedUpperDry = 1.0;
    double cachedUpperWet = 0.0;
    double cachedOutGainDb = -999.0;
    double cachedOutGainLin = 1.0;
    double cachedCeilDb = -999.0;
    double cachedCeilLin = 1.0;
    double cachedTargetNoteForBp = -999.0;
    double cachedDynGain = 1.0;
    hba::dsp::BallisticParams cachedBp{};

    // Smoothed meter values
    double outPeakL = 0.0;
    double outPeakR = 0.0;
    double grDb = 0.0;

    TelemetrySnapshot tel{};

    void liveSnapshotChanged(bool held) noexcept HBA_NONBLOCKING {
        hasLiveSnapshot.store(held, std::memory_order_release);
        liveHitVersion.fetch_add(1, std::memory_order_release);
    }

    void prepareLiveSnapshotSlots() {
        const std::lock_guard<std::mutex> lock(snapshotReadMutex);
        const int hitLen = capture.hitLength();
        for (int pass = 0; pass < 4; ++pass) {
            auto& slot = liveSnapshotExchange.writable();
            slot.sampleRate = sampleRate;
            slot.name = "Live Capture";
            slot.left.assign(static_cast<std::size_t>(hitLen), 0.0f);
            slot.right.assign(static_cast<std::size_t>(hitLen), 0.0f);
            slot.refRms = 0.20;
            slot.wave.fill(0.0f);
            slot.imprint = {0.92f, 0.56f, 0.38f, 0.28f, 0.21f, 0.16f, 0.12f, 0.09f};
            liveSnapshotExchange.publish();
            (void)liveSnapshotExchange.pull();
        }
        liveSnapshotChanged(false);
    }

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
        prepareLiveSnapshotSlots();
        reset();
    }

    // What sounds now: the hits playing, the space, the filters, saturation and followers. The captured hits stay.
    // A phrase is timed to the bar it was launched in and a note let go is over, so neither plays on later.
    void clearAudio() noexcept HBA_NONBLOCKING {
        solver.stop();
        midiTriggerPending = midiTriggerPending && noteHeld;
        space.reset();
        for (auto& v : voices)
            v = {};
        nextVoice = 0;
        smoothDynGain = 1.0;
        ringEnv = 0.0;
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
        controlCounter = 0;
        cachedGlideMs = -1.0;
        cachedGlideAlpha = 1.0;
        cachedSatAmt = -1.0;
        cachedSatDrv = 1.0;
        cachedSatComp = 1.0;
        cachedSatWet = 0.0;
        cachedSpaceMix = -1.0;
        cachedUpperDry = 1.0;
        cachedUpperWet = 0.0;
        cachedOutGainDb = -999.0;
        cachedOutGainLin = 1.0;
        cachedCeilDb = -999.0;
        cachedCeilLin = 1.0;
        cachedTargetNoteForBp = -999.0;
        cachedDynGain = 1.0;
        outPeakL = outPeakR = grDb = 0.0;
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        solver.reset();
        capture.reset();
        midiSustaining = false;
        sustainPhase = 0.0;
        sustainLastInt = -1;
        currentInstHz = 11.6;
        currentFusion = 0.0;
        ringTargetHz = 87.307;
        snapHoldFrames = 0;
        auditionHoldFrames = 0;
        lastLandingErrMs = 0.0;
        lastSubCorr = 1.0;
        prevFireParam = false;
        prevLatchParam = false;
        prevInAutoWindow = false;
        prevCyclePos = 0.0;
        freePpq = 0.0;
        phraseLeftSeconds.store(0.0, std::memory_order_relaxed);
        noteStack.clear();
        noteHeld = false;
        midiTriggerPending = false;
        midiFirstNoteSnap = false;
        useMidiTarget = false;
        startOnTargetNote = true;
        tickClock = {};
        freeSec = 0.0;
        modPlayback = {};
        noteAgeSec = 0.0;
        noteAgePpq = 0.0;
        releaseNotePpq = -1.0;
        modSources = {};
        modSumsState = {};
        modSends = {};
        pitchBendSemitones = 0.0f;
        modWheel = 0.0f;
        timbre = 0.5f;
        aftertouch = 0.0f;
        if (!capture.hasLiveHit())
            liveSnapshotChanged(false);
        tel = {};
        tel.sampleRate = static_cast<float>(sampleRate);
        tel.hitWave = kit.wavePreview(0);
        tel.imprint = kit.imprint(0);
    }

    bool hasUserSample() const noexcept HBA_NONBLOCKING { return userSampleExchange.current().valid(); }

    ActiveSource resolveSource(const Params& p) const noexcept HBA_NONBLOCKING {
        const auto mode = static_cast<SourceMode>(p.choice(ParamId::source));
        if (mode == SourceMode::internal)
            return ActiveSource::kit;
        if (mode == SourceMode::sample)
            return hasUserSample() ? ActiveSource::sample : ActiveSource::kit;
        if (mode == SourceMode::live)
            return ActiveSource::live;
        // Auto mode: live captured transient first, then dropped user sample, then internal kit.
        if (capture.hasLiveHit())
            return ActiveSource::live;
        if (hasUserSample())
            return ActiveSource::sample;
        return ActiveSource::kit;
    }

    double currentRefRms(const Params& p) const noexcept HBA_NONBLOCKING {
        const ActiveSource src = resolveSource(p);
        if (src == ActiveSource::live && capture.hasLiveHit())
            return capture.latchedRms();
        if (src == ActiveSource::sample && hasUserSample())
            return userSampleExchange.current().refRms;
        return kit.refRms(p.choice(ParamId::kitHit));
    }

    const std::array<float, 8>& currentImprint(const Params& p) const noexcept HBA_NONBLOCKING {
        const ActiveSource src = resolveSource(p);
        if (src == ActiveSource::live && capture.hasLiveHit())
            return capture.imprint();
        if (src == ActiveSource::sample && hasUserSample())
            return userSampleExchange.current().imprint;
        return kit.imprint(p.choice(ParamId::kitHit));
    }

    void fireGrain(const Params& p, double instHz, double fusion, double triggerFrac, double dynGain = 1.0,
                   bool centerPan = false) noexcept HBA_NONBLOCKING {
        const ActiveSource src = resolveSource(p);
        if (src == ActiveSource::live && !capture.hasLiveHit())
            return;

        int hitLen = kit.length();
        double rateRatio = 1.0;
        if (src == ActiveSource::live) {
            hitLen = capture.hitLength();
        } else if (src == ActiveSource::sample) {
            const auto& us = userSampleExchange.current();
            hitLen = us.frames();
            rateRatio = us.sampleRate / sampleRate;
        }
        if (hitLen < 64)
            return;

        auto& v = voices[static_cast<std::size_t>(nextVoice)];
        const int voiceIdx = nextVoice;
        nextVoice = (nextVoice + 1) % static_cast<int>(voices.size());

        const double grainWidth = std::clamp(static_cast<double>(p[ParamId::grainWidth]), 0.50, 2.50);
        const double maxDiscreteFrames = std::min(static_cast<double>(hitLen) / std::max(rateRatio, 0.125),
                                                  0.60 * sampleRate); // keep discrete sample triggers tight & musical
        const double psolaLen =
            std::clamp(grainWidth * sampleRate / std::max(instHz, 10.0), 0.006 * sampleRate, maxDiscreteFrames);
        const double envLen = maxDiscreteFrames * (1.0 - fusion) + psolaLen * fusion;

        const double pitchSemi =
            static_cast<double>(p[ParamId::grainPitch]) + static_cast<double>(p[ParamId::pitchTrack]) * 12.0 * fusion;
        const double step = std::clamp(std::exp2(pitchSemi / 12.0), 0.25, 4.0) * rateRatio;
        const double srcSampleRate =
            (src == ActiveSource::sample) ? userSampleExchange.current().sampleRate : sampleRate;
        const double startOff = std::clamp(static_cast<double>(p[ParamId::captureStart]) * 0.001 * srcSampleRate, 0.0,
                                           static_cast<double>(hitLen) * 0.72);

        const bool rev = p.flag(ParamId::reverse);
        v.active = true;
        v.source = src;
        v.reverse = rev;
        v.windowed = (fusion > 0.02 || rev);
        v.kitIndex = p.choice(ParamId::kitHit);
        v.slot = capture.activeSlot();
        v.taken = 1.0;
        v.ends = false;
        v.step = step;
        v.envPos = 0.0;
        v.envLen = std::max(64.0, envLen);
        v.fusionAtLaunch = fusion;

        const double newest =
            src == ActiveSource::live ? capture.newestPosition(v.slot) : std::numeric_limits<double>::infinity();
        const double last = std::min(static_cast<double>(hitLen - 2), newest);
        if (!rev) {
            v.pos = std::clamp(startOff + (1.0 - triggerFrac) * step, 0.0, last);
        } else {
            const double revStart = std::min(last, startOff + v.envLen * step);
            v.pos = std::max(0.0, revStart - (1.0 - triggerFrac) * step);
            v.envLen = std::min(v.envLen, newest / step);
        }

        // Exact overlap-density RMS normalization smoothly bridging incoherent (sqrt) to coherent (linear) overlap,
        // with +2.2 dB discrete transient punch and ballistic dynamics contour applied cleanly per hit.
        const double overlap = std::max(1.0, instHz * (v.envLen / sampleRate) * 0.52);
        const double expNorm = 0.50 + 0.28 * fusion;
        const double discretePunch = 1.28 - 0.28 * fusion;
        v.gain = (discretePunch * std::clamp(dynGain, 0.05, 1.80)) / std::pow(overlap, expNorm);

        // Subtle alternating stereo grain scatter in discrete regime; collapses smoothly on fusion or centered Beat-1
        // snap.
        const double scatter = centerPan ? 0.0 : (0.26 * (1.0 - 0.55 * fusion) * ((voiceIdx & 1) == 0 ? 1.0 : -1.0));
        const double angle = (0.5 + scatter) * (0.5 * kPi);
        v.panL = std::cos(angle) * 1.41421356237;
        v.panR = std::sin(angle) * 1.41421356237;
    }

    // Reads a grain of the captured hit. A new hit takes over the grains already playing, over a few milliseconds so
    // that they make no click; a grain finishes one such move before the next.
    void readLive(GrainVoice& v, double step, double& outL, double& outR) const noexcept HBA_NONBLOCKING {
        if (v.taken >= 1.0 && v.slot != capture.activeSlot()) {
            v.formerSlot = v.slot;
            v.slot = capture.activeSlot();
            v.taken = 0.0;
            v.ends = v.pos > capture.newestPosition(v.slot);
        }
        if (!v.ends)
            capture.readHermite(v.slot, v.pos, outL, outR);
        if (v.taken < 1.0) {
            double formerL = 0.0, formerR = 0.0;
            capture.readHermite(v.formerSlot, v.pos, formerL, formerR);
            outL = formerL + v.taken * (outL - formerL);
            outR = formerR + v.taken * (outR - formerR);
            v.taken += step;
            v.active = !v.ends || v.taken < 1.0;
        }
    }

    // Moves a grain on. One faster than the hit coming in plays the newest of it once it has caught it up.
    void advance(GrainVoice& v) const noexcept HBA_NONBLOCKING {
        const double newest =
            v.source == ActiveSource::live ? capture.newestPosition(v.slot) : std::numeric_limits<double>::infinity();
        if (v.reverse)
            v.pos -= v.step;
        else
            v.pos = v.pos <= newest ? std::min(v.pos + v.step, newest) : v.pos + v.step;
        v.envPos += 1.0;
    }

    void launchPhrase(const Params& p, double bpm, double durationBeats) noexcept HBA_NONBLOCKING {
        if (!p.flag(ParamId::freeze))
            capture.latchCurrent();
        if (phraseGate <= 1.0e-5)
            capture.settle();
        const double durSec = std::max(0.05, durationBeats * 60.0 / bpm);
        const auto durFrames =
            std::max<std::int64_t>(128, static_cast<std::int64_t>(std::llround(durSec * sampleRate)));
        const double noteUse =
            useMidiTarget ? std::clamp(smoothTargetNote + static_cast<double>(pitchBendSemitones), 24.0, 84.0)
                          : (static_cast<double>(p[ParamId::targetNote]) + static_cast<double>(pitchBendSemitones));
        const auto bp = p.ballisticParams(bpm, noteUse);
        solver.launch(durFrames, bp);
        midiSustaining = false;
        ringEnv = 0.0;
        snapHoldFrames = 0;
        auditionHoldFrames = 0;
        sustainLastInt = -1;
        // The first hit comes before the next control step, which would set this.
        smoothDynGain = cachedDynGain = ballisticDynamicsGain(0.0, static_cast<double>(p[ParamId::dynamics]));
        const double startRef = currentRefRms(p) * smoothDynGain;
        rmsTrack = startRef * startRef;
    }

    void updateControl(const Params& baseParams, double bpm, double ppq, bool /*playing*/) noexcept HBA_NONBLOCKING {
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

        modCfg = runModulators(baseParams, routes, curves, tickClock, modSources, motionScale, modPlayback);
        modSumsState = modSums(routes, modSources, modSends);
        played = playedParams(baseParams, modSumsState);

        const double glideMs = std::max(0.0, static_cast<double>(played[ParamId::glideMs]));
        if (std::abs(glideMs - cachedGlideMs) > 1.0e-4) {
            cachedGlideMs = glideMs;
            cachedGlideAlpha =
                (glideMs <= 0.1) ? 1.0 : (1.0 - std::exp(-kFollowerTimeConstants / (glideMs * 0.001 * sampleRate)));
        }

        const double satAmt = std::clamp(static_cast<double>(played[ParamId::satDrive]), 0.0, 1.0);
        if (std::abs(satAmt - cachedSatAmt) > 1.0e-5) {
            cachedSatAmt = satAmt;
            if (satAmt > 1.0e-4) {
                cachedSatDrv = 1.0 + 6.0 * satAmt + 26.0 * satAmt * satAmt;
                constexpr double kSatRef = 0.155;
                cachedSatComp = kSatRef / std::max(std::tanh(kSatRef * cachedSatDrv), 1.0e-6);
                cachedSatWet = std::min(1.0, satAmt * 5.0);
            } else {
                cachedSatDrv = 1.0;
                cachedSatComp = 1.0;
                cachedSatWet = 0.0;
            }
        }

        const double spaceMix = std::clamp(static_cast<double>(played[ParamId::spaceMix]), 0.0, 1.0);
        if (std::abs(spaceMix - cachedSpaceMix) > 1.0e-5) {
            cachedSpaceMix = spaceMix;
            cachedUpperDry = std::cos(spaceMix * 0.40 * kPi);
            cachedUpperWet = std::sin(spaceMix * 0.50 * kPi) * 1.12;
        }
        space.updateControl(static_cast<double>(played[ParamId::spaceDecay]),
                            static_cast<double>(played[ParamId::spaceDamp]));

        const double outDb = static_cast<double>(played[ParamId::outputGain]);
        if (std::abs(outDb - cachedOutGainDb) > 1.0e-4) {
            cachedOutGainDb = outDb;
            cachedOutGainLin = hba::dsp::dbToGain(outDb);
        }
        const double ceilDb = static_cast<double>(played[ParamId::ceiling]);
        if (std::abs(ceilDb - cachedCeilDb) > 1.0e-4) {
            cachedCeilDb = ceilDb;
            cachedCeilLin = hba::dsp::dbToGain(ceilDb);
        }
        if (filterGate > 0.0) {
            const double baseCut = static_cast<double>(played[ParamId::filterCutoff]);
            const double fusionOct = static_cast<double>(played[ParamId::filterFusion]) * currentFusion * 4.0;
            const double effCut = std::clamp(baseCut * std::exp2(fusionOct), 20.0, 20000.0);
            const auto fModel = filterModelAt(played.choice(ParamId::filterModel));
            filterCoefs.set({fModel, effCut, static_cast<double>(played[ParamId::filterRes]),
                             static_cast<double>(played[ParamId::filterShape])},
                            filterRate);
        }
        const double effectiveNote = smoothTargetNote + static_cast<double>(pitchBendSemitones);
        cachedTargetNoteForBp = effectiveNote;
        cachedBp = played.ballisticParams(bpm, effectiveNote);
        if (solver.active()) {
            const double progressU = static_cast<double>(solver.frame()) /
                                     static_cast<double>(std::max<std::int64_t>(1, solver.totalFrames()));
            cachedDynGain = ballisticDynamicsGain(progressU, static_cast<double>(played[ParamId::dynamics]));
        } else {
            cachedDynGain = ballisticDynamicsGain(1.0, static_cast<double>(played[ParamId::dynamics]));
        }
    }

    void processBlock(const Params& baseParams, const Transport& transport, float* left, float* right, int numSamples,
                      const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (numSamples <= 0 || left == nullptr || right == nullptr)
            return;

        // Pull any newly dropped/cleared UserSample lock-free; cancel sample voices if swapped.
        if (userSampleExchange.pull()) {
            for (auto& v : voices)
                if (v.source == ActiveSource::sample)
                    v.active = false;
        }
        if (frozenRestoreExchange.pull()) {
            const auto& restored = frozenRestoreExchange.current();
            if (restored.valid()) {
                capture.restoreFrozenSample(restored);
            } else {
                capture.forgetHits();
                liveSnapshotChanged(false);
            }
        }

        // Apply any pending hit history slot selection lock-free.
        const std::uint32_t slotSeq = hitSlotReqSeq.load(std::memory_order_acquire);
        if (slotSeq != hitSlotSeenSeq) {
            hitSlotSeenSeq = slotSeq;
            capture.setLockedSlot(requestedHitSlot.load(std::memory_order_relaxed));
        }

        // Handle UI hit audition click (fires one crisp preview transient even when transport is stopped).
        const std::uint32_t audSeq = auditionReqSeq.load(std::memory_order_acquire);
        bool triggerAudition = false;
        if (audSeq != auditionSeenSeq) {
            auditionSeenSeq = audSeq;
            triggerAudition = true;
        }

        const double bpm = playedBpm(baseParams, transport.playing, transport.bpm);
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
        const double takeOverStep = 1.0 / (0.005 * sampleRate);
        const double fgAtkAlpha = 1.0 - std::exp(-1.0 / (0.001 * sampleRate));
        const double fgRelAlpha = 1.0 - std::exp(-1.0 / (0.025 * sampleRate));
        const double dynAlpha = 1.0 - std::exp(-1.0 / (0.0020 * sampleRate));
        const double ringDecay = std::exp(-1.0 / (0.14 * sampleRate));
        const double rmsAlpha = 1.0 - std::exp(-1.0 / (0.018 * sampleRate));
        const double meterDecay = std::exp(-1.0 / (0.18 * sampleRate));
        const double corrAlpha = 1.0 - std::exp(-1.0 / (0.060 * sampleRate));
        const double inputGainLin = hba::dsp::dbToGain(static_cast<double>(baseParams[ParamId::inputGain]));
        const double audioThreshLin = hba::dsp::dbToGain(static_cast<double>(baseParams[ParamId::audioThresh]));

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

            if (triggerAudition) {
                triggerAudition = false;
                auditionHoldFrames = std::max(128, static_cast<int>(0.28 * sampleRate));
                fireGrain(played, 6.0, 0.0, 1.0, 1.0, true);
            }

            // A sample that is not a number would stay in the follower and the captured hits: it plays as silence.
            const auto finite = [](float x) noexcept { return std::isfinite(x) ? static_cast<double>(x) : 0.0; };
            const double inL = finite(left[i]) * inputGainLin;
            const double inR = finite(right[i]) * inputGainLin;

            // Envelope follower (input or sidechain).
            const double envSrcL = envFromSc ? finite(scLeft[i]) : inL;
            const double envSrcR = (envFromSc && scRight != nullptr) ? finite(scRight[i]) : (envFromSc ? envSrcL : inR);
            const double envIn = std::min(1.0, 0.5 * (std::abs(envSrcL) + std::abs(envSrcR)) * envSensGain);
            envFollower += (envIn > envFollower ? envAtkAlpha : envRelAlpha) * (envIn - envFollower);

            // Feed band-selective rolling transient capture ring.
            const auto capBand = static_cast<CaptureBand>(played.choice(ParamId::captureBand));
            const bool audioOnset = capture.push(static_cast<float>(inL), static_cast<float>(inR), audioThreshLin,
                                                 played.flag(ParamId::freeze), capBand);

            // Trigger & phrase scheduling.
            const auto trigMode = static_cast<TriggerMode>(played.choice(ParamId::trigger));
            const bool midiTrig = trigMode == TriggerMode::midi;
            const auto shape = static_cast<Shape>(played.choice(ParamId::shape));
            const auto relMode = static_cast<ReleaseMode>(played.choice(ParamId::releaseMode));
            const double spanBeats = resolvedSpanBeats(played.choice(ParamId::span));
            const double cycleBeats = std::max(spanBeats, resolvedCycleBeats(played.choice(ParamId::cycle)));

            // Smooth target MIDI pitch glide (only in MIDI trigger mode; moving Target Pitch releases latched target).
            const float paramNoteNow = baseParams[ParamId::targetNote];
            if (std::abs(paramNoteNow - lastParamTargetNote) > 0.01f) {
                lastParamTargetNote = paramNoteNow;
                if (!(midiTrig && noteHeld))
                    useMidiTarget = false;
            }
            if (!midiTrig) {
                useMidiTarget = false;
                midiFirstNoteSnap = false;
            } else if (midiFirstNoteSnap) {
                smoothTargetNote = midiTargetNote;
                midiFirstNoteSnap = false;
            }
            const double targetNoteMod =
                static_cast<double>(played[ParamId::targetNote] - baseParams[ParamId::targetNote]);
            const double wantNote = (midiTrig && useMidiTarget) ? std::clamp(midiTargetNote + targetNoteMod, 24.0, 84.0)
                                                                : static_cast<double>(played[ParamId::targetNote]);
            if (startOnTargetNote || cachedGlideMs <= 0.1)
                smoothTargetNote = wantNote;
            else
                smoothTargetNote += cachedGlideAlpha * (wantNote - smoothTargetNote);
            startOnTargetNote = false;

            const bool fireNow = played.flag(ParamId::fire);
            const bool latchNow = played.flag(ParamId::latch);
            const bool fireEdge =
                (fireNow && !prevFireParam) || (latchNow && !prevLatchParam) || (midiTrig && midiTriggerPending);
            prevFireParam = fireNow;
            prevLatchParam = latchNow;
            midiTriggerPending = false;
            const bool heldNow = fireNow || latchNow || (midiTrig && noteHeld);

            // Auto Bar window detection: final spanBeats of each cycleBeats. A new cycle or the host's loop can start
            // the window again without leaving it, which shows as the position falling back.
            double cycPos = std::fmod(ppqNow, cycleBeats);
            if (cycPos < 0.0)
                cycPos += cycleBeats;
            const double winStart = std::max(0.0, cycleBeats - spanBeats);
            const bool inAutoWin = (trigMode == TriggerMode::autoBar) && (cycPos >= winStart);
            const bool enteredAutoWin = inAutoWin && (!prevInAutoWindow || prevCyclePos - cycPos > 0.25);
            prevInAutoWindow = inAutoWin;
            prevCyclePos = cycPos;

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
                gated = true;
            } else if (enteredAutoWin) {
                const double rem = std::max(0.125, cycleBeats - cycPos);
                launchPhrase(played, bpm, rem);
                gated = false;
            } else if (trigMode == TriggerMode::audio && audioOnset && !solver.active()) {
                capture.latchLoud();
                launchPhrase(played, bpm, spanBeats);
                gated = false;
            } else if (trigMode == TriggerMode::perform && heldNow && !solver.active() && !midiSustaining) {
                launchPhrase(played, bpm, spanBeats);
                gated = true;
            }

            // A Stutter never ends by itself: letting go ends it, or the phrase's length where nothing held it.
            if (shape == Shape::stutter && solver.active() && !heldNow &&
                (gated || solver.frame() >= solver.totalFrames()))
                solver.stop();
            if (midiSustaining && !noteHeld && !latchNow)
                midiSustaining = false;

            // Step closed-loop ballistic integrator, MIDI sustain, Beat-1 release tail, or UI hit audition.
            const double effectiveNote = smoothTargetNote + static_cast<double>(pitchBendSemitones);
            if (std::abs(effectiveNote - cachedTargetNoteForBp) > 1.0e-3) {
                cachedTargetNoteForBp = effectiveNote;
                cachedBp = played.ballisticParams(bpm, effectiveNote);
            }
            const auto& liveBp = cachedBp;
            bool phraseSounding = false;
            bool duckingActive = false;
            double activePhase = 0.0;
            double targetDynGain = 1.0;

            if (solver.active()) {
                phraseSounding = true;
                duckingActive = true;
                targetDynGain = cachedDynGain;
                const auto st = solver.step(liveBp);
                currentInstHz = st.instHz;
                currentFusion = st.fusion;
                activePhase = st.phase;
                if (st.triggered) {
                    fireGrain(played, st.instHz, st.fusion, st.triggerFrac, targetDynGain);
                    tel.phraseHit = {tel.phraseHit.count + 1, static_cast<double>(i) + st.triggerFrac,
                                     static_cast<float>(targetDynGain), static_cast<float>(effectiveNote)};
                }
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
                    } else if (relMode == ReleaseMode::snap) {
                        // Beat-1 Snap: fire one centered full-punch anchor transient right on Beat 1!
                        snapHoldFrames = std::max(128, static_cast<int>(0.15 * sampleRate));
                        fireGrain(played, 6.0, 0.0, 1.0, std::max(0.85, targetDynGain) * 1.15, true);
                    } else if (relMode == ReleaseMode::ring) {
                        // Beat-1 Ring: smooth exponential fused pitch/chord bloom tail into the next bar!
                        ringEnv = 1.0;
                        ringTargetHz = std::max(24.0, st.instHz);
                        sustainPhase = solver.phase();
                    }
                }
            } else if (midiSustaining) {
                phraseSounding = true;
                duckingActive = true;
                targetDynGain = cachedDynGain;
                currentInstHz = liveBp.targetHz;
                currentFusion = hba::dsp::fusionAmountForHz(currentInstHz);
                activePhase = sustainPhase;
                const double dPh = currentInstHz / sampleRate;
                const int curInt = static_cast<int>(std::floor(sustainPhase + 1.0e-9));
                if (curInt > sustainLastInt) {
                    sustainLastInt = curInt;
                    const double over = sustainPhase - static_cast<double>(curInt);
                    const double frac = std::clamp(1.0 - over / std::max(dPh, 1.0e-9), 0.0, 0.999999);
                    fireGrain(played, currentInstHz, currentFusion, frac, targetDynGain);
                }
                sustainPhase += dPh;
            } else if (ringEnv > 1.0e-3) {
                phraseSounding = true;
                targetDynGain = cachedDynGain * ringEnv;
                currentInstHz = ringTargetHz;
                currentFusion = hba::dsp::fusionAmountForHz(currentInstHz);
                activePhase = sustainPhase;
                sustainPhase += currentInstHz / sampleRate;
                ringEnv *= ringDecay;
                if (ringEnv <= 1.0e-3)
                    ringEnv = 0.0;
            } else if (snapHoldFrames > 0) {
                phraseSounding = true;
                --snapHoldFrames;
                currentFusion *= (1.0 - gateAlpha);
            } else if (auditionHoldFrames > 0) {
                phraseSounding = true;
                --auditionHoldFrames;
                currentFusion *= (1.0 - gateAlpha);
            } else {
                currentFusion *= (1.0 - gateAlpha);
            }

            smoothDynGain += dynAlpha * (targetDynGain - smoothDynGain);

            // Smooth 2.5 ms phrase gate and 25 ms filter/saturation gate (prevents ladder thermal noise floor
            // from leaking into idle dry pass-through or keeping SpaceStage above -90 dBFS).
            phraseGate += gateAlpha * ((phraseSounding ? 1.0 : 0.0) - phraseGate);
            const double fgTarget = (phraseSounding || phraseGate > 1.0e-4) ? 1.0 : 0.0;
            const bool fgOpening = (filterGate == 0.0 && fgTarget > 0.0);
            const double fgAlpha = fgTarget > filterGate ? fgAtkAlpha : fgRelAlpha;
            filterGate += fgAlpha * (fgTarget - filterGate);
            if (filterGate < 1.0e-6)
                filterGate = 0.0;
            if (fgOpening && filterGate > 0.0) {
                const double baseCut = static_cast<double>(played[ParamId::filterCutoff]);
                const double fusionOct = static_cast<double>(played[ParamId::filterFusion]) * currentFusion * 4.0;
                const double effCut = std::clamp(baseCut * std::exp2(fusionOct), 20.0, 20000.0);
                const auto fModel = filterModelAt(played.choice(ParamId::filterModel));
                filterCoefs.set({fModel, effCut, static_cast<double>(played[ParamId::filterRes]),
                                 static_cast<double>(played[ParamId::filterShape])},
                                filterRate);
            }

            // Render active PSOLA grain pool.
            double gL = 0.0;
            double gR = 0.0;
            if (phraseGate > 1.0e-5) {
                const auto& userSample = userSampleExchange.current();
                for (auto& v : voices) {
                    if (!v.active)
                        continue;
                    if (v.envPos >= v.envLen || v.pos < 0.0) {
                        v.active = false;
                        continue;
                    }
                    double sL = 0.0;
                    double sR = 0.0;
                    if (v.source == ActiveSource::live)
                        readLive(v, takeOverStep, sL, sR);
                    else if (v.source == ActiveSource::sample && userSample.valid())
                        userSample.readHermite(v.pos, sL, sR);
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
                    advance(v);
                }

                // Soft RMS stabilizer keeping discrete->fused loudness steady while faithfully preserving
                // the ballistic dynamics contour (crescendo or gravity bounce decay) across 30 Hz!
                const double refRms = currentRefRms(played) * std::max(0.08, smoothDynGain);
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

            // Single-clock phase-synchronous harmonic / chord carrier & mono sub anchor (zero beating!).
            const double refRms = currentRefRms(played);
            const double rad = kTwoPi * activePhase;
            const auto tone = static_cast<CarrierTone>(played.choice(ParamId::carrierTone));
            const auto chord = static_cast<ChordMode>(played.choice(ParamId::chordMode));
            const double fusionDrive = std::clamp(static_cast<double>(played[ParamId::fusionDrive]), 0.0, 1.0);
            const double subLevel = std::clamp(static_cast<double>(played[ParamId::subLevel]), 0.0, 1.0);
            const auto subOct = static_cast<SubOctave>(played.choice(ParamId::subOctave));
            const double subMult = (subOct == SubOctave::down) ? 0.5 : ((subOct == SubOctave::up) ? 2.0 : 1.0);

            const double dynScale = std::clamp(smoothDynGain, 0.0, 1.8);
            const double carrierAmt = currentFusion * fusionDrive * refRms * 1.45 * phraseGate * dynScale;
            double carrierL = 0.0;
            double carrierR = 0.0;
            if (carrierAmt > 1.0e-6) {
                carrierSampleStereo(tone, chord, rad, currentInstHz, sampleRate, currentImprint(played), carrierL,
                                    carrierR);
                carrierL *= carrierAmt;
                carrierR *= carrierAmt;
            }
            const double subFund =
                (currentFusion * subLevel * refRms * 1.60 * phraseGate * dynScale) * std::sin(subMult * rad);

            // Upper band: shared 23-model studio filter with bidirectional Fusion Sweep + ADAA2 + Character + Width.
            double hiL = 0.0;
            double hiR = 0.0;
            if (filterGate > 0.0) {
                hiL = filterL.process(filterCoefs, snHiL + carrierL, -1.0) * filterGate;
                hiR = filterR.process(filterCoefs, snHiR + carrierR, +1.0) * filterGate;

                // ADAA2 harmonic glue (zero aliasing) with analytic RMS-preserving drive scaling.
                if (cachedSatAmt > 1.0e-4) {
                    const double sL = satL.process(hiL * cachedSatDrv) * cachedSatComp;
                    const double sR = satR.process(hiR * cachedSatDrv) * cachedSatComp;
                    hiL += cachedSatWet * (sL - hiL);
                    hiR += cachedSatWet * (sR - hiR);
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
            double spL = 0.0;
            double spR = 0.0;
            if (cachedSpaceMix > 1.0e-5)
                space.process(hiL, hiR, spL, spR);
            else if (!space.isQuiet())
                space.process(0.0, 0.0, spL, spR);

            // Sub band: 100% mono phase-locked anchor when subLock is enabled.
            double upperL = hiL * cachedUpperDry + spL * cachedUpperWet;
            double upperR = hiR * cachedUpperDry + spR * cachedUpperWet;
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
            const double duckGate = duckingActive ? phraseGate : 0.0;
            const double dryGain = 1.0 - mix * dryDuck * duckGate;

            double outL = inL * dryGain + wetL * mix;
            double outR = inR * dryGain + wetR * mix;

            outL *= cachedOutGainLin;
            outR *= cachedOutGainLin;

            // Zero-latency linked C^2 output safety ceiling.
            if (played.flag(ParamId::limit)) {
                const double gain = hba::dsp::softClipLinked(outL, outR, 0.85 * cachedCeilLin, cachedCeilLin);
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

        // Publish freshly captured/locked live transient into pre-allocated SampleExchange slot (zero alloc!).
        if (capture.consumeSnapshotDirty()) {
            auto& dst = liveSnapshotExchange.writable();
            if (capture.copyActiveTo(dst)) {
                liveSnapshotExchange.publish();
                liveSnapshotChanged(true);
            }
        }

        tempoNow.store(bpm, std::memory_order_relaxed);
        phraseLeftSeconds.store(
            solver.active() ? static_cast<double>(solver.totalFrames() - solver.frame()) / sampleRate : 0.0,
            std::memory_order_relaxed);

        const double blockDecay = std::pow(meterDecay, static_cast<double>(numSamples));
        outPeakL = std::max(blockMaxOutL, outPeakL * blockDecay);
        outPeakR = std::max(blockMaxOutR, outPeakR * blockDecay);
        grDb = std::max(blockMaxGrDb, grDb * blockDecay);

        // Publish telemetry snapshot.
        const ActiveSource srcNow = resolveSource(played);
        tel.sampleRate = static_cast<float>(sampleRate);
        tel.bpm = static_cast<float>(bpm);
        tel.active = (outPeakL > 1.0e-4 || outPeakR > 1.0e-4 || solver.active() || midiSustaining || ringEnv > 1.0e-3 ||
                      phraseGate > 0.01);
        tel.note = activeMidiNote;
        tel.noteHeld = noteHeld;
        tel.phraseActive = solver.active() || midiSustaining || ringEnv > 1.0e-3;
        tel.phraseProgress =
            solver.active() ? static_cast<float>(static_cast<double>(solver.frame()) /
                                                 static_cast<double>(std::max<std::int64_t>(1, solver.totalFrames())))
                            : ((midiSustaining || ringEnv > 1.0e-3) ? 1.0f : 0.0f);
        tel.instHz = static_cast<float>(currentInstHz);
        tel.fusion = static_cast<float>(currentFusion);
        tel.targetHz = static_cast<float>(resolvedTargetHz(smoothTargetNote + static_cast<double>(pitchBendSemitones),
                                                           static_cast<double>(played[ParamId::fineTune])));
        tel.landingErrMs = static_cast<float>(lastLandingErrMs);
        tel.capturedLive = capture.hasLiveHit();
        tel.hasUserSample = hasUserSample();
        tel.activeSourceKind = static_cast<int>(srcNow);
        tel.activeHitSlot = capture.activeSlot();
        tel.lockedHitSlot = capture.lockedSlot();
        tel.hitSlotCount = capture.validSlotCount();
        tel.hitSlotPeaks = capture.slotPeaks();
        tel.detectorEnvDb = capture.detectorEnvDb();
        tel.subCorr = static_cast<float>(lastSubCorr);
        tel.imprint = currentImprint(played);
        if (srcNow == ActiveSource::live && capture.hasLiveHit())
            tel.hitWave = capture.wavePreview();
        else if (srcNow == ActiveSource::sample && hasUserSample())
            tel.hitWave = userSampleExchange.current().wave;
        else
            tel.hitWave = kit.wavePreview(played.choice(ParamId::kitHit));

        tel.envLevel = static_cast<float>(std::clamp(envFollower, 0.0, 1.0));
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
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }

void Engine::setUserSample(const UserSample& sample) {
    const std::lock_guard<std::mutex> lock(impl_->sampleWriteMutex);
    impl_->userSampleExchange.writable() = sample;
    impl_->userSampleExchange.publish();
}

void Engine::clearUserSample() {
    const std::lock_guard<std::mutex> lock(impl_->sampleWriteMutex);
    impl_->userSampleExchange.writable() = {};
    impl_->userSampleExchange.publish();
}

void Engine::restoreFrozenLiveSample(const UserSample& sample) {
    const std::lock_guard<std::mutex> lock(impl_->sampleWriteMutex);
    const double dstSr = std::max(impl_->sampleRate, 8000.0);
    const double srcSr = std::max(sample.sampleRate, 8000.0);
    UserSample resampled = sample;
    if (sample.valid() && std::abs(srcSr - dstSr) > 1.0) {
        const double ratio = srcSr / dstSr;
        const int maxOut = std::max(64, impl_->capture.hitLength());
        const int outFrames =
            std::clamp(static_cast<int>(std::llround(static_cast<double>(sample.frames()) / ratio)), 64, maxOut);
        resampled.left.assign(static_cast<std::size_t>(outFrames), 0.0f);
        resampled.right.assign(static_cast<std::size_t>(outFrames), 0.0f);
        for (int i = 0; i < outFrames; ++i) {
            double l = 0.0, r = 0.0;
            sample.readHermite(static_cast<double>(i) * ratio, l, r);
            resampled.left[static_cast<std::size_t>(i)] = static_cast<float>(l);
            resampled.right[static_cast<std::size_t>(i)] = static_cast<float>(r);
        }
        resampled.sampleRate = dstSr;
    }
    // Until a block takes this hit up, the one held before it is not the engine's any more.
    impl_->liveSnapshotChanged(false);
    impl_->frozenRestoreExchange.writable() = std::move(resampled);
    impl_->frozenRestoreExchange.publish();
}

bool Engine::copyActiveLiveSample(UserSample& out) const {
    const std::lock_guard<std::mutex> lock(impl_->snapshotReadMutex);
    (void)impl_->liveSnapshotExchange.pull();
    if (!impl_->hasLiveSnapshot.load(std::memory_order_acquire))
        return false;
    const auto& cur = impl_->liveSnapshotExchange.current();
    if (!cur.valid())
        return false;
    out = cur;
    out.name = "Live Capture";
    return true;
}

std::uint32_t Engine::liveHitVersion() const noexcept { return impl_->liveHitVersion.load(std::memory_order_acquire); }

void Engine::selectHitSlot(int slot) noexcept {
    impl_->requestedHitSlot.store(slot, std::memory_order_relaxed);
    impl_->hitSlotReqSeq.fetch_add(1, std::memory_order_release);
}

void Engine::auditionHit() noexcept { impl_->auditionReqSeq.fetch_add(1, std::memory_order_release); }

void Engine::noteOn(int midiNote, int channel) noexcept HBA_NONBLOCKING {
    const int clamped = std::clamp(midiNote, 0, 127);
    const bool wasEmpty = impl_->noteStack.empty();
    impl_->noteStack.press(clamped, channel);
    impl_->noteHeld = true;
    impl_->noteAgeSec = 0.0;
    impl_->noteAgePpq = 0.0;
    impl_->releaseNotePpq = -1.0;
    ++impl_->noteSeed;
    impl_->activeMidiNote = clamped;
    impl_->midiTargetNote = std::clamp(static_cast<double>(clamped), 24.0, 84.0);
    if (wasEmpty)
        impl_->midiFirstNoteSnap = true;
    impl_->useMidiTarget = true;
    impl_->midiTriggerPending = true;
}

void Engine::noteOff(int midiNote, int channel) noexcept HBA_NONBLOCKING {
    if (!impl_->noteStack.release(std::clamp(midiNote, 0, 127), channel))
        return;
    if (impl_->noteStack.empty()) {
        impl_->noteHeld = false;
        impl_->releaseNotePpq = impl_->noteAgePpq;
    } else {
        impl_->activeMidiNote = impl_->noteStack.top();
        impl_->midiTargetNote = std::clamp(static_cast<double>(impl_->activeMidiNote), 24.0, 84.0);
    }
}

void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING {
    impl_->pitchBendSemitones = std::clamp(semitones, -48.0f, 48.0f);
}
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING { impl_->modWheel = std::clamp(norm01, 0.0f, 1.0f); }
void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING { impl_->timbre = std::clamp(norm01, 0.0f, 1.0f); }
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->aftertouch = std::clamp(norm01, 0.0f, 1.0f);
}

void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    impl_->noteStack.clear();
    impl_->noteHeld = false;
    impl_->midiSustaining = false;
    impl_->ringEnv = 0.0;
    impl_->snapHoldFrames = 0;
    impl_->releaseNotePpq = impl_->noteAgePpq;
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    impl_->processBlock(params, transport, left, right, numSamples, scLeft, scRight);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING { return 0; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sampleRate; }

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    // Auto Bar launches a phrase every cycle, and a held Fire or Latch keeps launching them: with no input, the kit or
    // the player's sample plays on.
    if (static_cast<TriggerMode>(params.choice(ParamId::trigger)) == TriggerMode::autoBar ||
        params.flag(ParamId::fire) || params.flag(ParamId::latch))
        return std::numeric_limits<double>::infinity();
    // The last hit or note can launch a phrase as the input ends, or has launched one at another tempo.
    const double phrase = std::max(resolvedSpanBeats(params.choice(ParamId::span)) * 60.0 /
                                       impl_->tempoNow.load(std::memory_order_relaxed),
                                   impl_->phraseLeftSeconds.load(std::memory_order_relaxed));
    return phrase + releaseSeconds(params, routes);
}

double Engine::releaseSeconds(const Params& params, const ModRoutes& routes) const noexcept {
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
    const auto relMode = static_cast<ReleaseMode>(params.choice(ParamId::releaseMode));
    // ReleaseMode::ring decays ringEnv = exp(-t / 0.14) down to 1e-3 (0.967 s) plus 25 ms filterGate decay to -90 dBFS.
    const double relTail = relMode == ReleaseMode::ring ? 1.30 : (relMode == ReleaseMode::snap ? 0.35 : 0.30);
    return std::max(0.35, spaceTail + relTail);
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->tel; }

} // namespace rc
