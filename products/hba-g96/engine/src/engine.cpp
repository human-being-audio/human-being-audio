// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ts/engine.h"

#include "halo.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/adsr.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/extrema_ola.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/voice_allocator.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <future>
#include <limits>
#include <mutex>
#include <unordered_map>

namespace ts {

namespace {

inline double expCoefFromMs(double ms, double sr) noexcept HBA_NONBLOCKING {
    const double sec = std::max(0.0005, ms * 0.001);
    return 1.0 - std::exp(-2.302585092994046 / (sec * sr));
}

// A silky convex attack aimed at 1.08, a decay that lands on the sustain level, and a release free at -100 dB.
inline constexpr hba::dsp::AdsrShape kEnvShape{.attackAim = 1.08, .snapToSustain = true, .freeLevel = 1.0e-5};

struct Grain {
    bool active = false;
    bool reverse = false;
    bool isShimmer = false;
    int cellIndex = 0;
    double readPos = 0.0;
    double rate = 1.0;
    double lengthSamples = 2048.0;
    double ageSamples = 0.0;
    double gain = 1.0;
    double pan = 0.0;
    double panL = 0.7071;
    double panR = 0.7071;
    double smoothness = 0.5;
    double transientness = 0.0;
    double aaCoef = 1.0;
    double aaL = 0.0;
    double aaR = 0.0;
};

struct Voice {
    static constexpr int kMaxGrains = 8;

    bool active = false;
    bool held = false;
    bool sustained = false;
    bool isTouch = false;
    int touchSlot = -1;
    int note = 60;
    int channel = 1;
    float velocity = 0.8f;
    double playedVelocity = 0.8; // a fresh note's own; one that carries the voice on is eased to
    std::uint64_t age = 0u;

    double currentMidi = 60.0;
    double targetMidi = 60.0;
    double mpeBend = 0.0;     // normalized -1..+1
    double mpeSlide = 0.0;    // normalized -1..+1
    double mpePressure = 0.0; // normalized 0..1

    double spawnCountdown = 0.0;
    int spawnedCount = 0;
    int lastCellIndex = 0;
    Params memberParams{};
    double slideOffset = 0.0, pressureOctaves = 0.0;
    double cursorX = 0.42;
    double cursorY = 0.45;
    double cutoffHz = 0.0;

    hba::dsp::Adsr ampEnv{kEnvShape};
    hba::dsp::Adsr modEnv{kEnvShape};
    std::array<Grain, kMaxGrains> grains{};

    hba::dsp::Filter filtL{};
    hba::dsp::Filter filtR{};
    hba::dsp::FilterCoefs filtCoefs{};
    hba::dsp::Oversampler os2L{};
    hba::dsp::Oversampler os2R{};
    hba::dsp::Oversampler os4L{};
    hba::dsp::Oversampler os4R{};

    void prepare(double sr) {
        filtL.prepare(sr);
        filtR.prepare(sr);
        os2L.prepare(2);
        os2R.prepare(2);
        os4L.prepare(4);
        os4R.prepare(4);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        active = false;
        held = false;
        sustained = false;
        isTouch = false;
        touchSlot = -1;
        ampEnv.reset();
        modEnv.reset();
        for (auto& g : grains)
            g.active = false;
        filtL.reset();
        filtR.reset();
        os2L.reset();
        os2R.reset();
        os4L.reset();
        os4R.reset();
        spawnCountdown = 0.0;
        spawnedCount = 0;
    }
};

// Fast deterministic audio-thread PRNG.
struct RtRng {
    std::uint32_t s = 0x9e3779b9u;
    double unit() noexcept HBA_NONBLOCKING {
        s ^= s << 13u;
        s ^= s >> 17u;
        s ^= s << 5u;
        return static_cast<double>(s & 0x00ffffffu) / static_cast<double>(0x01000000u);
    }
    double bipolar() noexcept HBA_NONBLOCKING { return 2.0 * unit() - 1.0; }
};

double shimmerSemitones(ShimmerMode mode, int counter) noexcept HBA_NONBLOCKING {
    switch (mode) {
    case ShimmerMode::octUp:
        return 12.0;
    case ShimmerMode::fifth:
        return 7.0;
    case ShimmerMode::octFifth:
        return (counter & 1) == 0 ? 12.0 : 7.0;
    case ShimmerMode::subDown:
        return -12.0;
    case ShimmerMode::choir:
        return (counter & 1) == 0 ? 12.0 : -12.0;
    }
    return 12.0;
}

} // namespace

struct Engine::Impl {
    static constexpr int kMaxVoices = 12;
    static constexpr int kControlInterval = 32;

    double sr = 48000.0;
    hba::dsp::FilterRate filtRate = hba::dsp::FilterRate::make(48000.0);
    hba::dsp::FilterRate filtRate2x = hba::dsp::FilterRate::make(96000.0);
    hba::dsp::FilterRate filtRate4x = hba::dsp::FilterRate::make(192000.0);
    std::atomic<int> oversamplingOverride{0};
    std::atomic<int> activeOsFactor{1};

    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    hba::dsp::TuningTable tuning = hba::dsp::TuningTable::equal12();
    ModSends lastSends{};
    ModSourceValues modSources{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};

    std::array<Voice, kMaxVoices> voices{};
    hba::dsp::MemberNotes monoStack{};
    std::array<double, 17> chanBend{};
    std::array<double, 17> chanSlide{};
    std::array<double, 17> chanPressure{};
    double memberBendRangeSt = 48.0;
    bool mpeEnabled = false;
    hba::dsp::MemberPedals pedals{};
    VoiceMode lastVoiceMode = VoiceMode::poly;
    GlideMode lastGlideMode = GlideMode::legato;
    bool hasPlayedNote = false;
    std::uint64_t voiceCounter = 0u;
    int lastMidiNote = 48;
    float lastVelocity = 0.8f;

    // Smooth mono sub anchor state.
    double subPhase = 0.0;
    double subHz = 65.406;
    double subEnv = 0.0;
    double lastSubMidi = -1000.0;
    double lastSubRefPitch = 440.0;
    double cachedTargetSubHz = 65.406;

    // Smooth orbit & modulator timeline state.
    double orbitPhase = 0.0;
    ModSums lastSums{};
    double modFreeSeconds = 0.0;
    double modPpq = 0.0;
    double noteRetrigSec = 0.0;
    // Beats since the note began. It adds up what is played, so the song starting or looping cannot turn it back.
    double notePpq = 0.0;
    double lastBlockPpq = 0.0;
    double noteReleasePpq = -1.0;
    std::uint32_t noteSeed = 0u;
    double lastHaloMixForTrig = -1.0;
    double cachedDryMix = 1.0;
    double cachedWetMix = 0.0;
    int freezeCellIndex = -1;
    bool wasFrozen = false;
    bool prevTouchActive = false;
    int prevTouchNote = 48;
    int prevTouchChord = 0;

    // Master LR4 mono sub split, post-FX sub scrub HP, HIIR-oversampled ADAA2 Warmth, 8x8 Kronecker Halo & spectrum.
    hba::dsp::Lr4Split splitL{};
    hba::dsp::Lr4Split splitR{};
    hba::dsp::Lr4Highpass postSubHpL{};
    hba::dsp::Lr4Highpass postSubHpR{};
    hba::dsp::Adaa2<hba::dsp::TanhShaper> warmthL{};
    hba::dsp::Adaa2<hba::dsp::TanhShaper> warmthR{};
    hba::dsp::Oversampler warmOs2L{};
    hba::dsp::Oversampler warmOs2R{};
    hba::dsp::Oversampler warmOs4L{};
    hba::dsp::Oversampler warmOs4R{};
    std::array<double, 8> lowDelayL{};
    std::array<double, 8> lowDelayR{};
    std::array<double, 8> subDelay{};
    std::size_t lowDelayPos = 0u;
    detail::KroneckerHalo halo{};

    // Smoothed master parameters (zipper-free live mouse performance!).
    double smCursorX = 0.42;
    double smCursorY = 0.45;
    double smRadius = 0.16;
    double smCutoff = 4800.0;
    double smWarmth = 0.22;
    double smSubLevel = 0.30;
    double smHaloMix = 0.24;
    double smOutGain = 1.0;
    double smSpread = 1.15;

    // Real-time sub correlation & lightweight 32-band resonator spectrum for UI.
    hba::dsp::Lr4Lowpass subProbeL{};
    hba::dsp::Lr4Lowpass subProbeR{};
    double subCorrDot = 1.0e-6;
    double subCorrLL = 1.0e-6;
    double subCorrRR = 1.0e-6;
    double subCorrelation = 1.0;
    double smoothedLimiterGrDb = 0.0;

    std::array<hba::dsp::SvfCoefs, kTelemetrySpecBins> specCoefs{};
    std::array<hba::dsp::SvfState, kTelemetrySpecBins> specStates{};
    std::array<double, kTelemetrySpecBins> specEnv{};
    double specAttCoef = 0.01;
    double specRelCoef = 0.002;
    bool specActive = false;

    RtRng rng{};

    bool anyNoteHeld() const noexcept HBA_NONBLOCKING {
        for (const auto& v : voices)
            if (v.active && (v.held || v.sustained))
                return true;
        return false;
    }

    void latchReleaseIfIdle() noexcept HBA_NONBLOCKING {
        if (noteReleasePpq < 0.0 && !anyNoteHeld())
            noteReleasePpq = notePpq;
    }

    void prepare(double sampleRate) {
        sr = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, 8000.0, 192000.0);
        filtRate = hba::dsp::FilterRate::make(sr);
        filtRate2x = hba::dsp::FilterRate::make(sr * 2.0);
        filtRate4x = hba::dsp::FilterRate::make(sr * 4.0);
        for (auto& v : voices)
            v.prepare(sr * 4.0); // allocate comb buffers for up to 4x oversampling
        warmOs2L.prepare(2);
        warmOs2R.prepare(2);
        warmOs4L.prepare(4);
        warmOs4R.prepare(4);
        halo.prepare(sr);
        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const double hz = std::min(0.45 * sr, spectrumBandHz(static_cast<double>(b)));
            specCoefs[static_cast<std::size_t>(b)] = hba::dsp::SvfCoefs::make(hz, 3.2, sr);
        }
        specAttCoef = expCoefFromMs(12.0, sr);
        specRelCoef = expCoefFromMs(60.0, sr);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& v : voices)
            v.reset();
        monoStack.clear();
        for (auto& x : chanBend)
            x = 0.0;
        for (auto& x : chanSlide)
            x = 0.0;
        for (auto& x : chanPressure)
            x = 0.0;
        memberBendRangeSt = 48.0;
        splitL.reset();
        splitR.reset();
        postSubHpL.reset();
        postSubHpR.reset();
        warmthL.reset();
        warmthR.reset();
        warmOs2L.reset();
        warmOs2R.reset();
        warmOs4L.reset();
        warmOs4R.reset();
        for (auto& x : lowDelayL)
            x = 0.0;
        for (auto& x : lowDelayR)
            x = 0.0;
        for (auto& x : subDelay)
            x = 0.0;
        lowDelayPos = 0u;
        halo.reset();
        subProbeL.reset();
        subProbeR.reset();
        for (auto& s : specStates)
            s.reset();
        for (auto& x : specEnv)
            x = 0.0;
        specActive = false;
        subPhase = 0.0;
        subEnv = 0.0;
        lastSubMidi = -1000.0;
        lastSubRefPitch = 440.0;
        cachedTargetSubHz = 65.406;
        orbitPhase = 0.0;
        lastSums = {};
        modFreeSeconds = 0.0;
        modPlayback = {};
        modPpq = 0.0;
        noteRetrigSec = 0.0;
        notePpq = 0.0;
        lastBlockPpq = 0.0;
        noteReleasePpq = -1.0;
        noteSeed = 0u;
        lastHaloMixForTrig = -1.0;
        cachedDryMix = 1.0;
        cachedWetMix = 0.0;
        subCorrDot = 1.0e-6;
        subCorrLL = 1.0e-6;
        subCorrRR = 1.0e-6;
        subCorrelation = 1.0;
        smoothedLimiterGrDb = 0.0;
        freezeCellIndex = -1;
        wasFrozen = false;
        prevTouchActive = false;
        prevTouchNote = 48;
        prevTouchChord = 0;
        pedals = {};
        hasPlayedNote = false;
        voiceCounter = 0u;
        rng = RtRng{};
        for (auto& x : modSources)
            x = 0.0;
        for (auto& x : lastSends)
            x = 0.0f;
    }

    bool returnToHeld(Voice& v) noexcept HBA_NONBLOCKING {
        if (lastVoiceMode == VoiceMode::poly)
            return false;
        const auto key = monoStack.top();
        if (key.note < 0)
            return false;
        v.note = key.note;
        v.targetMidi = tuning.keyMidi(key.note);
        v.age = ++voiceCounter;
        lastMidiNote = key.note;
        if (mpeEnabled) {
            v.channel = key.channel;
            v.velocity = key.velocity;
            const auto ch = static_cast<std::size_t>(key.channel);
            v.mpeBend = chanBend[ch];
            v.mpeSlide = chanSlide[ch];
            v.mpePressure = std::max(chanPressure[ch], static_cast<double>(key.pressure));
        }
        if (lastVoiceMode == VoiceMode::mono) {
            v.ampEnv.trigger();
            v.modEnv.trigger();
        }
        return true;
    }

    int allocateVoice(int midiNote, int channel, VoiceMode mode, bool isTouch,
                      int touchSlot = -1) noexcept HBA_NONBLOCKING {
        if (isTouch) {
            for (int i = 0; i < kMaxVoices; ++i)
                if (voices[static_cast<std::size_t>(i)].active && voices[static_cast<std::size_t>(i)].isTouch &&
                    voices[static_cast<std::size_t>(i)].touchSlot == touchSlot)
                    return i;
        }
        if (mode != VoiceMode::poly && !isTouch) {
            for (int i = 0; i < kMaxVoices; ++i)
                if (voices[static_cast<std::size_t>(i)].active && !voices[static_cast<std::size_t>(i)].isTouch)
                    return i;
        }
        return static_cast<int>(hba::dsp::chooseVoice(
            voices,
            [&](const Voice& v) {
                return v.active && !v.isTouch && v.note == midiNote && (!mpeEnabled || v.channel == channel);
            },
            [](const Voice& v) { return !v.active; },
            // Released voices before held ones, the quietest first, then the oldest; a touch voice is never taken.
            [](const Voice& v) {
                return v.isTouch ? std::numeric_limits<double>::infinity()
                                 : (v.held ? 10.0 : 0.0) + v.ampEnv.level() + static_cast<double>(v.age) * 1.0e-9;
            }));
    }

    int pickCellForVoice(const Terrain& terrain, double vx, double vy, double radius, MapMode mapMode,
                         GrainMode grainMode, int spawnIdx) noexcept HBA_NONBLOCKING {
        if (terrain.cellCount <= 0)
            return 0;
        if (freezeCellIndex >= 0 && freezeCellIndex < terrain.cellCount)
            return freezeCellIndex;

        const auto m = static_cast<std::size_t>(std::clamp<int>(static_cast<int>(mapMode), 0, 2));
        int nearestIdx = 0;
        int secondIdx = -1;
        double nearestD2 = 1.0e9;
        double secondD2 = 1.0e9;

        for (int i = 0; i < terrain.cellCount; ++i) {
            const auto& site = terrain.cells[static_cast<std::size_t>(i)].maps[m];
            const double dx = vx - static_cast<double>(site.x);
            const double dy = vy - static_cast<double>(site.y);
            const double d2 = dx * dx + dy * dy;
            if (d2 < nearestD2) {
                secondD2 = nearestD2;
                secondIdx = nearestIdx;
                nearestD2 = d2;
                nearestIdx = i;
            } else if (d2 < secondD2) {
                secondD2 = d2;
                secondIdx = i;
            }
        }

        // Silk mode tracks the cursor's Voronoi cell continuously with zero hop-rate flutter,
        // gently blending only its immediate neighbor when Radius widens beyond 18%.
        if (grainMode == GrainMode::silk) {
            if (secondIdx >= 0 && radius > 0.18 && secondD2 <= (radius * 1.45) * (radius * 1.45)) {
                const double blendProb = std::clamp((radius - 0.18) * 0.85, 0.0, 0.30);
                const double u = hba::dsp::frac(static_cast<double>(spawnIdx) * 0.6180339887498949);
                if (u < blendProb)
                    return secondIdx;
            }
            return nearestIdx;
        }

        // Prism attack always nails the exact cell directly under the cursor.
        if (grainMode == GrainMode::prism && spawnIdx == 0)
            return nearestIdx;

        // Cloud (and Prism sustain): lush golden-ratio spatial swarm across Voronoi cells inside Radius.
        const double sigma = std::max(0.015, radius * (grainMode == GrainMode::prism ? 0.38 : 0.72));
        const double inv2Sig2 = 1.0 / (2.0 * sigma * sigma);
        std::array<double, kMaxCells> weights{};
        double weightSum = 0.0;
        for (int i = 0; i < terrain.cellCount; ++i) {
            const auto& site = terrain.cells[static_cast<std::size_t>(i)].maps[m];
            const double dx = vx - static_cast<double>(site.x);
            const double dy = vy - static_cast<double>(site.y);
            const double d2 = dx * dx + dy * dy;
            if (d2 <= (radius * 2.2) * (radius * 2.2)) {
                const double w = std::exp(-d2 * inv2Sig2);
                weights[static_cast<std::size_t>(i)] = w;
                weightSum += w;
            }
        }
        if (weightSum <= 1.0e-9)
            return nearestIdx;

        const double u = hba::dsp::frac(static_cast<double>(spawnIdx) * 0.6180339887498949 + 0.35 * rng.unit());
        double target = u * weightSum;
        for (int i = 0; i < terrain.cellCount; ++i) {
            target -= weights[static_cast<std::size_t>(i)];
            if (target <= 0.0)
                return i;
        }
        return nearestIdx;
    }

    void spawnGrain(Voice& voice, const Terrain& terrain, const Params& p, double voiceX, double voiceY,
                    double totalBendSemi) noexcept HBA_NONBLOCKING {
        if (!terrain.valid())
            return;

        // Pick a free grain slot, or overwrite the oldest finishing grain.
        int slot = -1;
        double oldestFrac = -1.0;
        for (int i = 0; i < Voice::kMaxGrains; ++i) {
            const auto& g = voice.grains[static_cast<std::size_t>(i)];
            if (!g.active) {
                slot = i;
                break;
            }
            const double frac = g.ageSamples / std::max(1.0, g.lengthSamples);
            if (frac > oldestFrac) {
                oldestFrac = frac;
                slot = i;
            }
        }
        if (slot < 0)
            return;

        const auto grainMode = static_cast<GrainMode>(p.choice(ParamId::grainMode));
        const auto mapMode = static_cast<MapMode>(p.choice(ParamId::mapMode));
        const auto shimMode = static_cast<ShimmerMode>(p.choice(ParamId::shimmerMode));
        const double grainSizeMs = std::clamp(static_cast<double>(p[ParamId::grainSizeMs]), 18.0, 360.0);
        const double density = std::clamp(static_cast<double>(p[ParamId::density]), 1.0, 8.0);
        const double smoothness = std::clamp(static_cast<double>(p[ParamId::smoothness]), 0.0, 1.0);
        const double pitchLock = std::clamp(static_cast<double>(p[ParamId::pitchLock]), 0.0, 1.0);
        const double grainPitchSemi = static_cast<double>(p[ParamId::grainPitch]);
        const double shimmerAmt = std::clamp(static_cast<double>(p[ParamId::shimmer]), 0.0, 1.0);
        const double spread = std::clamp(static_cast<double>(p[ParamId::stereoSpread]), 0.0, 2.0);
        const double attackSnap = std::clamp(static_cast<double>(p[ParamId::attackSnap]), 0.0, 1.0);
        const double cellNorm = std::clamp(static_cast<double>(p[ParamId::cellNorm]), 0.0, 1.0);
        const double revProb = std::clamp(static_cast<double>(p[ParamId::reverseProb]), 0.0, 1.0);
        const double octaveShift = 12.0 * std::round(static_cast<double>(p[ParamId::octave]));

        const int cellIdx = pickCellForVoice(terrain, voiceX, voiceY, smRadius, mapMode, grainMode, voice.spawnedCount);
        voice.lastCellIndex = cellIdx;
        const auto& cell = terrain.cells[static_cast<std::size_t>(cellIdx)];

        const bool isFirstAttack = (voice.spawnedCount == 0 && grainMode == GrainMode::prism && attackSnap > 0.05);
        const bool isShimmer = !isFirstAttack && shimmerAmt > 0.02 && (rng.unit() < (0.48 * shimmerAmt));
        const double shimSemi = isShimmer ? shimmerSemitones(shimMode, voice.spawnedCount) : 0.0;

        // Exact YIN Pitch-Lock playback ratio (log-pitch blended cleanly between raw & cell-F0 normalized!).
        const double offsetSemi =
            (voice.currentMidi - voice.targetMidi) + octaveShift + totalBendSemi + grainPitchSemi + shimSemi;
        const double targetHz = tuning.noteToHz(voice.note, offsetSemi);
        const double cellF0 = (cell.pitchConf > 0.25f && cell.f0Hz > 30.0f) ? static_cast<double>(cell.f0Hz)
                                                                            : static_cast<double>(terrain.medianF0Hz);
        const double lockedRate = std::clamp(targetHz / std::max(25.0, cellF0), 0.125, 6.0);
        const double rawRate = std::clamp(targetHz / 261.625565, 0.125, 6.0);
        double rate = rawRate * std::pow(lockedRate / rawRate, pitchLock);
        // Scale rate if user sample rate differs from host sample rate! After the musical limits above, never before: a
        // limit on the scaled rate would hold back a file recorded faster than the host.
        rate *= (terrain.sampleRate / sr);

        // Adaptive grain length: snap to integer pitch period in Silk & Prism sustain so COLA never buzzes!
        double desiredSamples = std::clamp(grainSizeMs * 0.001 * sr, 0.014 * sr, 0.42 * sr);
        if (grainMode != GrainMode::cloud && !isFirstAttack) {
            const double outPeriodSamples = sr / std::max(30.0, targetHz);
            desiredSamples = hba::dsp::snapIntegerPeriodLength(desiredSamples, outPeriodSamples,
                                                               static_cast<double>(cell.pitchConf));
        }

        const bool reverse = !isFirstAttack && revProb > 0.01 && (rng.unit() < revProb);

        // Effective window smoothness per mode:
        double effSmooth = smoothness;
        if (isFirstAttack)
            effSmooth = smoothness * (1.0 - 0.85 * attackSnap);
        else if (grainMode == GrainMode::cloud)
            effSmooth = std::min(1.0, smoothness + 0.18);

        // Find live reference grain in this voice for rate-aware WSOLA phase alignment!
        int refIdx = -1;
        double bestRefCenter = 1.0e9;
        for (int i = 0; i < Voice::kMaxGrains; ++i) {
            if (i == slot)
                continue;
            const auto& og = voice.grains[static_cast<std::size_t>(i)];
            if (!og.active || og.isShimmer || og.reverse != reverse)
                continue;
            const double frac = og.ageSamples / std::max(1.0, og.lengthSamples);
            const double distMid = std::abs(frac - 0.45);
            if (distMid < bestRefCenter) {
                bestRefCenter = distMid;
                refIdx = i;
            }
        }

        const double maxSafePos = std::max(8.0, static_cast<double>(terrain.frameCount()) - 4.0);
        const double halfSpan = 0.5 * desiredSamples * rate;
        const double maxStart = std::max(2.0, maxSafePos - desiredSamples * rate);
        // On short user samples where desiredSamples * rate exceeds buffer length, start right at the cell
        // center and let ping-pong boundary reflection sustain seamlessly instead of forcing sample 2!
        double startPos = isFirstAttack ? cell.startSample : (cell.centerSample - 0.35 * halfSpan);
        startPos =
            (maxStart > 4.0) ? std::clamp(startPos, 2.0, maxStart) : std::clamp(cell.centerSample, 2.0, maxSafePos);

        // Stereo pan: full continuous response across 0..200% Spread (true mono at 0%, wide bloom at 200%).
        const double goldenPan = std::sin(static_cast<double>(voice.spawnedCount) * 2.399963229728653);
        const double spreadNorm = std::min(1.0, spread);
        const double spreadHyper = std::max(0.0, spread - 1.0);
        const double panSpread = (grainMode == GrainMode::silk)
                                     ? (0.22 * spreadNorm + 0.34 * spreadHyper)
                                     : ((isShimmer ? 0.92 : 0.78) * spreadNorm + 0.18 * spreadHyper);
        const double pan = std::clamp(goldenPan * panSpread, -0.95, 0.95);
        const double panAngle = 0.25 * hba::dsp::kPi * (pan + 1.0);
        const double panL = std::cos(panAngle);
        const double panR = std::sin(panAngle);

        double coherence = 0.0;
        if (!reverse && !isFirstAttack && refIdx >= 0 && grainMode != GrainMode::cloud) {
            const auto& ref = voice.grains[static_cast<std::size_t>(refIdx)];
            // As long in time at every file rate: half a cycle either way always holds a start in phase.
            const double maxRad = 640.0 * std::max(1.0, terrain.sampleRate / 48000.0);
            // Every place searched is one the grain can start from: limited to the file afterwards, a cell near either
            // end would lose the alignment, and with it the pitch.
            const double lastStart = std::max(2.0, maxSafePos - desiredSamples * rate);
            const double searchRad = std::min(
                std::clamp(0.75 * std::max<double>(cell.periodSamples, 64.0), 64.0, maxRad), 0.5 * (lastStart - 2.0));
            startPos = std::clamp(startPos, 2.0 + searchRad, lastStart - searchRad);
            // Align right at the peak of the Hann overlap window (tMid), where constructive/destructive
            // interference actually determines audio smoothness and loudness!
            const double overlapRem = std::max(64.0, ref.lengthSamples - ref.ageSamples);
            const double tMid = std::clamp(0.45 * overlapRem, 32.0, 0.38 * desiredSamples);
            const double refMidPos = ref.readPos + tMid * ref.rate;
            const double candMidPos = startPos + tMid * rate;
            // bestWsolaAlignedStart compares 48 points, at steps of at most 8 samples, and reaches 1024 samples either
            // way. Over less than half a cycle of the note, places out of phase compare as well as those in phase.
            const double spacing = std::max(1.0, std::min(0.5 * sr / targetHz / 48.0, 8.0 / std::max(rate, ref.rate)));
            const int spans = std::max(1, static_cast<int>(std::ceil(searchRad / 1024.0)));
            const double reach = searchRad / spans;
            double bestMid = candMidPos;
            double corr = -1.0;
            for (int span = 0; span < spans; ++span) {
                double c = 0.0;
                const double mid = hba::dsp::bestWsolaAlignedStart(
                    terrain.mono.data(), terrain.frameCount(), refMidPos, ref.rate * spacing,
                    candMidPos + static_cast<double>(2 * span + 1 - spans) * reach, rate * spacing, reach, &c);
                if (c > corr) {
                    corr = c;
                    bestMid = mid;
                }
            }
            startPos = std::clamp(bestMid - tMid * rate, 2.0, lastStart);

            // Empirically measure true stereo pairwise coherence across ALL active overlapping grains
            // (handles vibrato, chorus detuning, golden-angle pan spread, and arbitrary user recordings).
            if (!isShimmer) {
                double rhoSum = 0.0;
                double weightSum = 0.0;
                const std::size_t nFrames = terrain.frameCount();
                for (int gi = 0; gi < Voice::kMaxGrains; ++gi) {
                    if (gi == slot)
                        continue;
                    const auto& og = voice.grains[static_cast<std::size_t>(gi)];
                    if (!og.active || og.isShimmer)
                        continue;
                    const double ogRem = og.lengthSamples - og.ageSamples;
                    if (ogRem < 64.0)
                        continue;
                    const double wOverlap = std::min(ogRem, desiredSamples) / std::max(64.0, desiredSamples);
                    double dot = 0.0, eOg = 0.0, eCand = 0.0;
                    const double probeOffsets[3] = {0.25 * ogRem, 0.50 * ogRem, 0.75 * ogRem};
                    for (double off : probeOffsets) {
                        for (int k = 0; k < 12; ++k) {
                            const double dt = off + static_cast<double>(k) * 3.0;
                            const double op = og.readPos + dt * (og.reverse ? -og.rate : og.rate);
                            const double cp = startPos + dt * rate;
                            const double oL = hba::dsp::readCatmullRom(terrain.left.data(), nFrames, op) * og.panL;
                            const double oR = hba::dsp::readCatmullRom(terrain.right.data(), nFrames, op) * og.panR;
                            const double cL = hba::dsp::readCatmullRom(terrain.left.data(), nFrames, cp) * panL;
                            const double cR = hba::dsp::readCatmullRom(terrain.right.data(), nFrames, cp) * panR;
                            dot += oL * cL + oR * cR;
                            eOg += oL * oL + oR * oR;
                            eCand += cL * cL + cR * cR;
                        }
                    }
                    const double denom = std::sqrt(std::max(1.0e-12, eOg * eCand));
                    rhoSum += wOverlap * std::clamp(dot / denom, -0.35, 0.96);
                    weightSum += wOverlap;
                }
                const double stereoRho = (weightSum > 1.0e-6) ? std::clamp(rhoSum / weightSum, 0.0, 0.94) : 0.30;
                coherence = (grainMode == GrainMode::silk) ? stereoRho : (0.75 * stereoRho);
            } else {
                coherence = 0.04;
            }
        } else if (!reverse && !isFirstAttack) {
            startPos = hba::dsp::snapToNearestExtremaAnchor(terrain.mono.data(), terrain.frameCount(), startPos, 160.0);
            coherence = (grainMode == GrainMode::silk && !isShimmer) ? 0.30 : 0.04;
        } else if (reverse) {
            startPos = std::clamp(cell.centerSample + 0.5 * halfSpan, desiredSamples * rate + 2.0, maxSafePos);
            coherence = 0.04;
        }

        // Exact effective overlap (accounting for period-snapped grain length vs nominal scheduled hop!).
        const double nominalSamples = std::clamp(grainSizeMs * 0.001 * sr, 0.014 * sr, 0.42 * sr);
        const double actualOverlap = std::clamp(density * (desiredSamples / std::max(64.0, nominalSamples)), 1.0,
                                                static_cast<double>(Voice::kMaxGrains));
        const double compGain = hba::dsp::overlapCompensationGain(actualOverlap, coherence, effSmooth,
                                                                  static_cast<double>(cell.transientness));
        const double normBoost = 1.0 + cellNorm * (static_cast<double>(cell.normGain) - 1.0);
        const double shimWeight = isShimmer ? (0.45 + 0.55 * shimmerAmt) : 1.0;
        const double attackBoost = isFirstAttack ? (1.0 + 0.35 * attackSnap) : 1.0;

        // Per-grain anti-aliasing 1-pole pre-filter when reading upward (ratio > 1.05).
        double aaCoef = 1.0;
        if (rate > 1.05) {
            const double aaFc = std::clamp(0.42 * sr / rate, 1200.0, 0.44 * sr);
            aaCoef = std::clamp(1.0 - std::exp(-hba::dsp::kTwoPi * aaFc / sr), 0.08, 1.0);
        }

        auto& g = voice.grains[static_cast<std::size_t>(slot)];
        g.active = true;
        g.reverse = reverse;
        g.isShimmer = isShimmer;
        g.cellIndex = cellIdx;
        g.readPos = startPos;
        g.rate = rate;
        g.lengthSamples = desiredSamples;
        g.ageSamples = 0.0;
        g.gain = compGain * normBoost * shimWeight * attackBoost;
        g.pan = pan;
        g.panL = panL;
        g.panR = panR;
        g.smoothness = effSmooth;
        g.transientness = static_cast<double>(cell.transientness);
        g.aaCoef = aaCoef;
        g.aaL = 0.0;
        g.aaR = 0.0;

        ++voice.spawnedCount;
    }
};

struct Engine::BuiltInBank {
    double sampleRate = 0.0;
    std::array<Terrain, kBuiltInSourceCount> terrains{};
};

std::shared_ptr<const Engine::BuiltInBank> Engine::acquireBuiltInBank(double sampleRate) {
    static std::mutex cacheMutex;
    static std::unordered_map<std::int64_t, std::weak_ptr<const Engine::BuiltInBank>> cache;
    // Kept for the next engine at its rate: the library measures each preset with an engine of its own, one after
    // another, and a plug-in can be closed and opened again.
    static std::shared_ptr<const Engine::BuiltInBank> newest;

    const std::int64_t key = static_cast<std::int64_t>(std::llround(sampleRate * 1000.0));
    {
        const std::lock_guard<std::mutex> lock(cacheMutex);
        if (const auto it = cache.find(key); it != cache.end()) {
            if (auto existing = it->second.lock())
                return existing;
        }
    }

    auto built = std::make_shared<Engine::BuiltInBank>();
    built->sampleRate = sampleRate;
    const auto build = [&](SourceKind kind) {
        const auto index = static_cast<std::size_t>(kind);
        buildSoundscapeTerrain(kind, sampleRate, built->terrains[index], index + 1);
    };
    // Balance the expensive choir against the bowed strings and Reese.
    // Prepare can use one helper, or run it inline if no thread is available.
    static_assert(kBuiltInSourceCount == 6, "Assign each new soundscape to a preparation group");
    auto choirGroup = std::async([&] {
        build(SourceKind::glassChoir);
        build(SourceKind::tapeKeys);
        build(SourceKind::rainFoley);
    });
    build(SourceKind::bowedMetal);
    build(SourceKind::reeseMorph);
    build(SourceKind::pluckHarp);
    choirGroup.get();

    const std::lock_guard<std::mutex> lock(cacheMutex);
    // Prune expired weak entries so changing sample rates never accumulates dead slots.
    for (auto it = cache.begin(); it != cache.end();) {
        if (it->second.expired())
            it = cache.erase(it);
        else
            ++it;
    }
    if (const auto it = cache.find(key); it != cache.end()) {
        if (auto existing = it->second.lock())
            return existing;
    }
    cache[key] = built;
    newest = built;
    return built;
}

Engine::Engine() : impl_(std::make_unique<Impl>()), builtIns_(std::make_shared<const BuiltInBank>()) {
    builtInPtr_ = &builtIns_->terrains;
}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int /*maxBlockSize*/) {
    sampleRate_ = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, 8000.0, 192000.0);
    impl_->prepare(sampleRate_);
    if (!builtIns_ || builtIns_->sampleRate != sampleRate_) {
        builtIns_ = acquireBuiltInBank(sampleRate_);
        builtInPtr_ = &builtIns_->terrains;
    }
}

void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }
void Engine::setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING { impl_->tuning = table; }
const hba::dsp::TuningTable& Engine::tuning() const noexcept HBA_NONBLOCKING { return impl_->tuning; }
void Engine::setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING {
    impl_->oversamplingOverride.store(factor, std::memory_order_relaxed);
}

int Engine::latencySamples() const noexcept {
    const int ov = impl_->oversamplingOverride.load(std::memory_order_relaxed);
    const int factor = (ov > 0) ? ov : impl_->activeOsFactor.load(std::memory_order_relaxed);
    return latencyForOversampling(factor);
}

const Terrain& Engine::builtInTerrain(SourceKind kind) const noexcept {
    const auto idx = static_cast<std::size_t>(std::clamp<int>(static_cast<int>(kind), 0, kBuiltInSourceCount - 1));
    return (*builtInPtr_)[idx];
}

void Engine::setTouchPlayState(bool active, float x, float y, int midiNote, int chordMode) noexcept {
    touchX_.store(std::clamp(x, 0.0f, 1.0f), std::memory_order_relaxed);
    touchY_.store(std::clamp(y, 0.0f, 1.0f), std::memory_order_relaxed);
    touchNote_.store(std::clamp(midiNote, 24, 96), std::memory_order_relaxed);
    touchChord_.store(std::clamp(chordMode, 0, 3), std::memory_order_relaxed);
    touchActive_.store(active, std::memory_order_release);
}

void Engine::noteOn(int midiNote, float velocity, int channel) noexcept HBA_NONBLOCKING {
    const int ch = std::clamp(channel, 1, 16);
    const int note = std::clamp(midiNote, 0, 127);
    if (!impl_->tuning.isMapped(note))
        return;
    const float vel = std::clamp(velocity, 0.05f, 1.0f);

    // Capture previous MIDI note BEFORE updating lastMidiNote so Always portamento glides cleanly!
    const int prevMidi = impl_->hasPlayedNote ? impl_->lastMidiNote : note;
    impl_->lastMidiNote = note;
    impl_->hasPlayedNote = true;
    impl_->lastVelocity = vel;
    impl_->noteRetrigSec = impl_->modFreeSeconds;
    impl_->notePpq = 0.0;
    impl_->noteReleasePpq = -1.0;
    ++impl_->noteSeed;
    impl_->monoStack.push(note, ch, vel);

    // Default allocation (VoiceMode resolved in process via held count; mono/legato reuses voice 0 when active).
    const int idx = impl_->allocateVoice(note, ch, impl_->lastVoiceMode, false);
    auto& v = impl_->voices[static_cast<std::size_t>(idx)];
    const bool wasActive = v.active;
    const bool wasHeldOverlap = wasActive && v.held;
    const bool legatoOverlap = (impl_->lastVoiceMode == VoiceMode::legato) && wasHeldOverlap;
    v.active = true;
    v.held = true;
    v.sustained = false;
    v.isTouch = false;
    v.touchSlot = -1;
    v.note = note;
    v.channel = ch;
    v.velocity = vel;
    v.age = ++impl_->voiceCounter;
    v.targetMidi = impl_->tuning.keyMidi(note);
    if (!wasActive || impl_->lastVoiceMode == VoiceMode::poly)
        v.currentMidi = (impl_->lastGlideMode == GlideMode::always) ? impl_->tuning.keyMidi(prevMidi) : v.targetMidi;
    else if (impl_->lastGlideMode == GlideMode::legato && !wasHeldOverlap)
        v.currentMidi = v.targetMidi;
    if (!wasActive) {
        v.playedVelocity = static_cast<double>(vel);
        v.spawnCountdown = 0.0;
        v.spawnedCount = 0;
        for (auto& g : v.grains)
            g.active = false;
        v.filtL.reset();
        v.filtR.reset();
        v.os2L.reset();
        v.os2R.reset();
        v.os4L.reset();
        v.os4R.reset();
    }
    v.mpeBend = impl_->chanBend[static_cast<std::size_t>(ch)];
    v.mpeSlide = impl_->chanSlide[static_cast<std::size_t>(ch)];
    v.mpePressure = impl_->mpeEnabled ? impl_->chanPressure[static_cast<std::size_t>(ch)] : 0.0;
    if (!legatoOverlap) {
        v.ampEnv.trigger();
        v.modEnv.trigger();
    }
}

void Engine::noteOff(int midiNote, int channel, float releaseVelocity) noexcept HBA_NONBLOCKING {
    if (channel >= 2) {
        for (auto& v : impl_->voices)
            if (v.held && v.note == midiNote && v.channel == channel)
                v.ampEnv.setReleaseVelocity(releaseVelocity);
    }
    const int ch = std::clamp(channel, 1, 16);
    impl_->monoStack.release(midiNote, ch);
    for (auto& v : impl_->voices) {
        if (!v.active || v.isTouch)
            continue;
        if (v.note == midiNote && (!impl_->mpeEnabled || v.channel == ch)) {
            if (v.held && impl_->returnToHeld(v))
                return;
            v.held = false;
            if (impl_->pedals.holds(v.channel)) {
                v.sustained = true;
            } else {
                v.ampEnv.release();
                v.modEnv.release();
            }
        }
    }
    impl_->latchReleaseIfIdle();
}

void Engine::allNotesOff(int member) noexcept HBA_NONBLOCKING {
    if (member)
        impl_->monoStack.clearMidi(member);
    else
        impl_->monoStack.clear();
    for (auto& v : impl_->voices) {
        if (member && (v.isTouch || v.channel != member || (v.held && impl_->returnToHeld(v))))
            continue;
        if (v.active) {
            v.held = false;
            v.sustained = false;
            v.ampEnv.release();
            v.modEnv.release();
        }
    }
    impl_->latchReleaseIfIdle();
}

void Engine::setChannelPitchBend(int channel, float normBend) noexcept HBA_NONBLOCKING {
    const int ch = std::clamp(channel, 1, 16);
    const double val = std::clamp(static_cast<double>(normBend), -1.0, 1.0);
    impl_->chanBend[static_cast<std::size_t>(ch)] = val;
    for (auto& v : impl_->voices)
        if (v.active && (!impl_->mpeEnabled || v.channel == ch))
            v.mpeBend = val;
}

void Engine::setChannelSlide(int channel, float normSlide) noexcept HBA_NONBLOCKING {
    const int ch = std::clamp(channel, 1, 16);
    const double val = std::clamp(static_cast<double>(normSlide), -1.0, 1.0);
    impl_->chanSlide[static_cast<std::size_t>(ch)] = val;
    for (auto& v : impl_->voices)
        if (v.active && (!impl_->mpeEnabled || v.channel == ch))
            v.mpeSlide = val;
}

void Engine::setChannelPressure(int channel, float pressure) noexcept HBA_NONBLOCKING {
    const int ch = std::clamp(channel, 1, 16);
    const double val = std::clamp(static_cast<double>(pressure), 0.0, 1.0);
    impl_->chanPressure[static_cast<std::size_t>(ch)] = val;
    for (auto& v : impl_->voices)
        if (v.active && (!impl_->mpeEnabled || v.channel == ch))
            v.mpePressure = val;
}

void Engine::setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING {
    if (std::isfinite(semitones))
        impl_->memberBendRangeSt = std::clamp(static_cast<double>(semitones), 1.0, 96.0);
}

void Engine::setNotePressure(int midiNote, float pressure, int member) noexcept HBA_NONBLOCKING {
    impl_->monoStack.setPressure(midiNote, std::clamp(pressure, 0.f, 1.f), member);
    const double val = std::clamp(static_cast<double>(pressure), 0.0, 1.0);
    for (auto& v : impl_->voices)
        if (v.active && !v.isTouch && v.note == midiNote && (!member || v.channel == member))
            v.mpePressure = val;
}

void Engine::setSustain(bool down, int member) noexcept HBA_NONBLOCKING {
    if (!impl_->pedals.set(down, member))
        return;
    for (auto& v : impl_->voices) {
        if (v.active && v.sustained && !v.held && !impl_->pedals.holds(v.channel)) {
            v.sustained = false;
            v.ampEnv.release();
            v.modEnv.release();
        }
    }
    impl_->latchReleaseIfIdle();
}

void Engine::clearNotePressures(int member) noexcept HBA_NONBLOCKING {
    impl_->monoStack.clearPressures(member);
    for (auto& v : impl_->voices)
        if (!member || member == v.channel)
            v.mpePressure = impl_->mpeEnabled ? impl_->chanPressure[static_cast<std::size_t>(v.channel)] : 0.0;
}

void Engine::clearMemberExpression() noexcept HBA_NONBLOCKING {
    impl_->chanBend = {};
    impl_->chanSlide = {};
    impl_->chanPressure = {};
    impl_->pedals = {};
    clearNotePressures();
}

void Engine::setMpeEnabled(bool enabled) noexcept HBA_NONBLOCKING { impl_->mpeEnabled = enabled; }

void Engine::process(const Params& params, const Transport& transport, const Expression& expr, float* outL, float* outR,
                     int numSamples, TelemetrySnapshot* telemetry) noexcept HBA_NONBLOCKING {
    hba::dsp::ScopedFlushDenormals noDenormals;
    if (numSamples <= 0 || !outL || !outR)
        return;

    // Pull any newly published user sample terrain wait-free.
    userTerrainExchange_.pull();
    impl_->tuning.setRefPitch(static_cast<double>(params[ParamId::refPitch]));

    setSustain(expr.sustain);

    // Handle direct mouse Voronoi Touch & Hold Chord audition voices (1..4 voices cleanly managed)!
    const bool tNow = touchActive_.load(std::memory_order_acquire);
    const int tNote = touchNote_.load(std::memory_order_relaxed);
    const int tChord = touchChord_.load(std::memory_order_relaxed);
    const bool touchChanged =
        tNow && (!impl_->prevTouchActive || tNote != impl_->prevTouchNote || tChord != impl_->prevTouchChord);
    if (touchChanged) {
        impl_->noteRetrigSec = impl_->modFreeSeconds;
        impl_->notePpq = 0.0;
        impl_->noteReleasePpq = -1.0;
        ++impl_->noteSeed;
        // Release any old touch voices first when re-voicing a chord.
        for (auto& v : impl_->voices) {
            if (v.active && v.isTouch) {
                v.held = false;
                v.ampEnv.release();
                v.modEnv.release();
            }
        }
        constexpr std::array<std::array<int, 4>, 4> kTouchIntervals{{
            {0, -1, -1, -1}, // 0: Single Note
            {0, 7, -1, -1},  // 1: Open 5th
            {0, 3, 7, 14},   // 2: Minor 9th
            {0, 4, 7, 11},   // 3: Major 7th
        }};
        const auto& ivs = kTouchIntervals[static_cast<std::size_t>(std::clamp(tChord, 0, 3))];
        int count = 0;
        for (int iv : ivs)
            if (iv >= 0)
                ++count;
        const float chordVel = (count <= 1) ? 0.85f : (count == 2 ? 0.72f : 0.62f);
        for (int slot = 0; slot < 4; ++slot) {
            if (ivs[static_cast<std::size_t>(slot)] < 0)
                continue;
            const int n = std::clamp(tNote + ivs[static_cast<std::size_t>(slot)], 24, 108);
            if (!impl_->tuning.isMapped(n))
                continue;
            const int idx = impl_->allocateVoice(n, 1, VoiceMode::poly, true, slot);
            auto& v = impl_->voices[static_cast<std::size_t>(idx)];
            v.active = true;
            v.held = true;
            v.sustained = false;
            v.isTouch = true;
            v.touchSlot = slot;
            v.note = n;
            v.channel = 1;
            v.velocity = chordVel;
            v.playedVelocity = static_cast<double>(chordVel);
            v.age = ++impl_->voiceCounter;
            v.currentMidi = impl_->tuning.keyMidi(n);
            v.targetMidi = v.currentMidi;
            v.spawnCountdown = static_cast<double>(slot) * 16.0;
            v.spawnedCount = 0;
            for (auto& g : v.grains)
                g.active = false;
            v.filtL.reset();
            v.filtR.reset();
            v.os2L.reset();
            v.os2R.reset();
            v.os4L.reset();
            v.os4R.reset();
            v.ampEnv.trigger();
            v.modEnv.trigger();
        }
    } else if (!tNow && impl_->prevTouchActive) {
        for (auto& v : impl_->voices) {
            if (v.active && v.isTouch) {
                v.held = false;
                v.ampEnv.release();
                v.modEnv.release();
            }
        }
        impl_->latchReleaseIfIdle();
    }
    impl_->prevTouchActive = tNow;
    impl_->prevTouchNote = tNote;
    impl_->prevTouchChord = tChord;

    // Resolve active Terrain (fall back cleanly to Glass Choir if User Sample isn't loaded yet).
    const auto srcKind = static_cast<SourceKind>(params.choice(ParamId::source));
    const Terrain& userTerr = userTerrainExchange_.current();
    const Terrain& terrain =
        (srcKind == SourceKind::userSample && userTerr.valid())
            ? userTerr
            : (*builtInPtr_)[static_cast<std::size_t>(std::clamp<int>(
                  srcKind == SourceKind::userSample ? 0 : static_cast<int>(srcKind), 0, kBuiltInSourceCount - 1))];

    const double bpm = std::clamp(std::isfinite(transport.bpm) ? transport.bpm : 120.0, kMinBpm, kMaxBpm);
    const double beatsPerSec = bpm / 60.0;
    const double dtBlock = static_cast<double>(numSamples) / impl_->sr;
    const double blockPpq = dtBlock * beatsPerSec;
    // The song's position is the block's start; a stopped song's own count is the block's end.
    if (transport.playing) {
        impl_->modPpq = transport.ppq;
        impl_->notePpq += impl_->lastBlockPpq;
    } else {
        impl_->modPpq += blockPpq;
        impl_->notePpq += blockPpq;
    }
    impl_->lastBlockPpq = blockPpq;
    impl_->modFreeSeconds += dtBlock;

    // Advance geometric Orbit phase (Free Hz or host-tempo synced bars).
    const auto orbitShape = static_cast<OrbitShape>(params.choice(ParamId::orbitShape));
    const bool orbitSynced = params.choice(ParamId::orbitSync) == 1;
    // Orbit X and Y are sources, so the orbit turns before this block's routes are summed, by the last block's sum.
    double orbitHz = Matrix::moved(params, impl_->lastSums, ParamId::orbitRate);
    if (orbitSynced) {
        const double q = kOrbitBarQuarters[static_cast<std::size_t>(params.choice(ParamId::orbitBars))];
        orbitHz = beatsPerSec / std::max(0.25, q);
    }
    impl_->orbitPhase = hba::dsp::frac(impl_->orbitPhase + dtBlock * orbitHz);

    // Compute representative envelope & active note for block-level modulation sources.
    double maxModEnv = 0.0;
    double maxAmpEnv = 0.0;
    for (const auto& v : impl_->voices) {
        if (!v.active)
            continue;
        maxModEnv = std::max(maxModEnv, v.modEnv.level());
        maxAmpEnv = std::max(maxAmpEnv, v.ampEnv.level());
    }

    const OrbitPoint rawOrb =
        evaluateOrbit(orbitShape, impl_->orbitPhase, static_cast<double>(params[ParamId::orbitDepth]));
    // Populate modulation sources and run shared hba::core::runModulators!
    for (int m = 0; m < kMacroCount; ++m)
        impl_->modSources[static_cast<std::size_t>(macroSource(m))] = static_cast<double>(params[macroParam(m)]);
    impl_->modSources[static_cast<std::size_t>(ModSource::env)] = maxModEnv;
    impl_->modSources[static_cast<std::size_t>(ModSource::orbitX)] = std::clamp(rawOrb.dx / 0.34, -1.0, 1.0);
    impl_->modSources[static_cast<std::size_t>(ModSource::orbitY)] = std::clamp(rawOrb.dy / 0.34, -1.0, 1.0);
    impl_->modSources[static_cast<std::size_t>(ModSource::key)] =
        std::clamp((static_cast<double>(impl_->lastMidiNote) - 60.0) / 48.0, -1.0, 1.0);
    impl_->modSources[static_cast<std::size_t>(ModSource::vel)] = static_cast<double>(impl_->lastVelocity);
    impl_->modSources[static_cast<std::size_t>(ModSource::bend)] = static_cast<double>(expr.pitchBend);
    impl_->modSources[static_cast<std::size_t>(ModSource::wheel)] = static_cast<double>(expr.modWheel);
    impl_->modSources[static_cast<std::size_t>(ModSource::slide)] = static_cast<double>(expr.slide);
    impl_->modSources[static_cast<std::size_t>(ModSource::pressure)] = static_cast<double>(expr.pressure);

    const double noteSecElapsed = std::max(0.0, impl_->modFreeSeconds - impl_->noteRetrigSec);
    const hba::dsp::LaneClock laneClock{
        .hostPpq = impl_->modPpq,
        .notePpq = impl_->notePpq,
        .freeSec = impl_->modFreeSeconds,
        .noteSec = noteSecElapsed,
        .releasePpq = impl_->noteReleasePpq,
        .seed = impl_->noteSeed,
    };
    double motionScale = static_cast<double>(params[ParamId::motion]);
    const auto liveMods = hba::core::runModulators<MotionTraits>(params, impl_->routes, impl_->curves, laneClock,
                                                                 impl_->modSources, motionScale, &impl_->modPlayback);

    impl_->lastSums = Matrix::sums(impl_->routes, impl_->modSources, impl_->lastSends);
    const auto& sums = impl_->lastSums;
    const Params played = Matrix::apply(params, sums);

    // A direct assignment replaces the stock gesture so its depth can also be reversed.
    if (impl_->mpeEnabled) {
        bool pressureCut = true, slideY = true;
        for (const auto& r : impl_->routes) {
            if (!r.active())
                continue;
            if (r.source == ModSource::pressure && r.dest == Matrix::destFor(ParamId::filterCutoff))
                pressureCut = false;
            if (r.source == ModSource::slide && r.dest == Matrix::destFor(ParamId::cursorY))
                slideY = false;
        }
        for (auto& v : impl_->voices) {
            if (!v.active || v.isTouch || v.channel < 2)
                continue;
            auto sources = impl_->modSources;
            auto& bend = sources[static_cast<std::size_t>(ModSource::bend)];
            auto& pressure = sources[static_cast<std::size_t>(ModSource::pressure)];
            auto& slide = sources[static_cast<std::size_t>(ModSource::slide)];
            bend = std::clamp(bend + v.mpeBend, -1.0, 1.0);
            pressure = std::max(pressure, v.mpePressure);
            slide = std::clamp(slide + v.mpeSlide, -1.0, 1.0);
            v.memberParams = Matrix::apply(params, Matrix::sums(impl_->routes, sources));
            v.slideOffset = slideY ? 0.35 * slide : 0.0;
            v.pressureOctaves = pressureCut ? 1.8 * pressure : 0.0;
        }
    }

    // Handle Freeze latch on current nearest cell.
    const bool frozenNow = played.on(ParamId::freeze);
    const auto mapMode = static_cast<MapMode>(played.choice(ParamId::mapMode));
    if (frozenNow && !impl_->wasFrozen) {
        impl_->freezeCellIndex = terrain.nearestCell(static_cast<double>(played[ParamId::cursorX]),
                                                     static_cast<double>(played[ParamId::cursorY]), mapMode);
    } else if (!frozenNow) {
        impl_->freezeCellIndex = -1;
    }
    impl_->wasFrozen = frozenNow;

    const auto voiceMode = static_cast<VoiceMode>(played.choice(ParamId::voiceMode));
    impl_->lastVoiceMode = voiceMode;
    const auto glideMode = static_cast<GlideMode>(played.choice(ParamId::glideMode));
    impl_->lastGlideMode = glideMode;
    const double glideMs = static_cast<double>(played[ParamId::glideMs]);
    const double glideCoef = (glideMs > 0.2) ? expCoefFromMs(glideMs, impl_->sr) : 1.0;
    const double bendRangeSemi =
        static_cast<double>(kBendSemitones[static_cast<std::size_t>(played.choice(ParamId::bendRange))]);
    const auto filterModel = filterModelAt(played.choice(ParamId::filterModel));
    const double velSens = std::clamp(static_cast<double>(played[ParamId::velSens]), 0.0, 1.0);
    const double subSplitHz = std::clamp(static_cast<double>(played[ParamId::subSplitHz]), 50.0, 220.0);
    const bool subLockOn = played.on(ParamId::subLock);
    const auto subOct = static_cast<SubOctave>(played.choice(ParamId::subOctave));
    const double haloDecayMs = std::clamp(static_cast<double>(played[ParamId::haloDecay]), 120.0, 8000.0);
    const double haloDampHz = std::clamp(static_cast<double>(played[ParamId::haloDamp]), 800.0, 16000.0);
    const double haloShim = std::clamp(static_cast<double>(played[ParamId::haloShimmer]), 0.0, 1.0);
    const double haloWidth = std::clamp(static_cast<double>(played[ParamId::haloWidth]), 0.0, 2.0);
    const bool limitOn = played.on(ParamId::limit);
    const double ceilingLin = std::pow(10.0, static_cast<double>(played[ParamId::ceiling]) * 0.05);
    const double outGainTarget = std::pow(10.0, static_cast<double>(played[ParamId::outputGain]) * 0.05);
    const int osOverride = impl_->oversamplingOverride.load(std::memory_order_relaxed);
    const int osFactor = (osOverride > 0) ? std::clamp(osOverride, 1, 4)
                                          : kQualityFactors[static_cast<std::size_t>(played.choice(ParamId::quality))];
    if (osFactor != impl_->activeOsFactor.load(std::memory_order_relaxed)) {
        impl_->activeOsFactor.store(osFactor, std::memory_order_relaxed);
        for (auto& v : impl_->voices) {
            v.filtL.reset();
            v.filtR.reset();
            v.os2L.reset();
            v.os2R.reset();
            v.os4L.reset();
            v.os4R.reset();
        }
        impl_->warmthL.reset();
        impl_->warmthR.reset();
        impl_->warmOs2L.reset();
        impl_->warmOs2R.reset();
        impl_->warmOs4L.reset();
        impl_->warmOs4R.reset();
        for (auto& z : impl_->lowDelayL)
            z = 0.0;
        for (auto& z : impl_->lowDelayR)
            z = 0.0;
        for (auto& z : impl_->subDelay)
            z = 0.0;
    }
    const hba::dsp::FilterRate& activeRate =
        (osFactor >= 4) ? impl_->filtRate4x : (osFactor == 2 ? impl_->filtRate2x : impl_->filtRate);

    const double susCoef = expCoefFromMs(8.0, impl_->sr);
    const hba::dsp::AdsrRates ampRates{
        expCoefFromMs(static_cast<double>(played[ParamId::ampAttack]), impl_->sr),
        expCoefFromMs(static_cast<double>(played[ParamId::ampDecay]), impl_->sr),
        susCoef,
        expCoefFromMs(static_cast<double>(played[ParamId::ampRelease]), impl_->sr),
    };
    const double ampS = static_cast<double>(played[ParamId::ampSustain]);
    const hba::dsp::AdsrRates modRates{
        expCoefFromMs(static_cast<double>(played[ParamId::envAttack]), impl_->sr),
        expCoefFromMs(static_cast<double>(played[ParamId::envDecay]), impl_->sr),
        susCoef,
        expCoefFromMs(static_cast<double>(played[ParamId::envRelease]), impl_->sr),
    };
    const double modS = static_cast<double>(played[ParamId::envSustain]);
    const double subEnvCoef = susCoef;
    impl_->halo.updateBlock(haloDecayMs, haloDampHz);

    const double smoothCoef = expCoefFromMs(14.0, impl_->sr);
    const double subGlideCoef = expCoefFromMs(12.0, impl_->sr);
    const double velocityCoef = hba::dsp::onePoleCoef(0.003, 1.0 / impl_->sr);
    const double lrCoefsG = subSplitHz;
    const auto lrCoefs = hba::dsp::butterworth(lrCoefsG, impl_->sr);
    // Probe strictly below the LR4 crossover transition skirt so SUB MONO measures the true sub-bass band.
    const auto subProbeCoefs = hba::dsp::butterworth(std::clamp(subSplitHz * 0.65, 35.0, 95.0), impl_->sr);

    const double targetCurX = std::clamp(static_cast<double>(played[ParamId::cursorX]), 0.0, 1.0);
    const double targetCurY = std::clamp(static_cast<double>(played[ParamId::cursorY]), 0.0, 1.0);
    const double targetRad = std::clamp(static_cast<double>(played[ParamId::radius]), 0.02, 0.60);
    const double targetCut = std::clamp(static_cast<double>(played[ParamId::filterCutoff]), 20.0, 18000.0);
    const double targetWarm = std::clamp(static_cast<double>(played[ParamId::warmth]), 0.0, 1.0);
    const double targetSub = std::clamp(static_cast<double>(played[ParamId::subLevel]), 0.0, 1.0);
    const double targetHalo = std::clamp(static_cast<double>(played[ParamId::haloMix]), 0.0, 1.0);
    const double targetSpread = std::clamp(static_cast<double>(played[ParamId::stereoSpread]), 0.0, 2.0);

    const double orbDepth = std::clamp(static_cast<double>(played[ParamId::orbitDepth]), 0.0, 1.0);
    const double orbInc = orbitHz / impl_->sr;

    // Enforce Mono/Legato voice trimming cleanly if switched mid-chord.
    if (voiceMode != VoiceMode::poly) {
        int newest = -1;
        std::uint64_t newestAge = 0u;
        for (int i = 0; i < Impl::kMaxVoices; ++i) {
            const auto& v = impl_->voices[static_cast<std::size_t>(i)];
            if (v.active && !v.isTouch && v.held && v.age > newestAge) {
                newestAge = v.age;
                newest = i;
            }
        }
        if (newest >= 0) {
            for (int i = 0; i < Impl::kMaxVoices; ++i) {
                auto& v = impl_->voices[static_cast<std::size_t>(i)];
                if (i != newest && v.active && !v.isTouch && v.held) {
                    v.held = false;
                    v.ampEnv.release();
                    v.modEnv.release();
                }
            }
        }
    }

    float blockPeakL = 0.0f;
    float blockPeakR = 0.0f;
    double minLimGain = 1.0;

    for (int s = 0; s < numSamples; ++s) {
        impl_->smCursorX += smoothCoef * (targetCurX - impl_->smCursorX);
        impl_->smCursorY += smoothCoef * (targetCurY - impl_->smCursorY);
        impl_->smRadius += smoothCoef * (targetRad - impl_->smRadius);
        impl_->smCutoff += smoothCoef * (targetCut - impl_->smCutoff);
        impl_->smWarmth += smoothCoef * (targetWarm - impl_->smWarmth);
        impl_->smSubLevel += smoothCoef * (targetSub - impl_->smSubLevel);
        impl_->smHaloMix += smoothCoef * (targetHalo - impl_->smHaloMix);
        impl_->smOutGain += smoothCoef * (outGainTarget - impl_->smOutGain);
        impl_->smSpread += smoothCoef * (targetSpread - impl_->smSpread);

        const double sampleOrbPhase =
            hba::dsp::frac(impl_->orbitPhase - dtBlock * orbitHz + static_cast<double>(s) * orbInc);
        const OrbitPoint orb = evaluateOrbit(orbitShape, sampleOrbPhase, orbDepth);

        double voiceBusL = 0.0;
        double voiceBusR = 0.0;
        double lowestMidi = 999.0;
        double lowestEnv = 0.0;

        const bool updateCoefs = (s & 15) == 0;
        const auto gMode = static_cast<GrainMode>(played.choice(ParamId::grainMode));

        for (int vi = 0; vi < Impl::kMaxVoices; ++vi) {
            auto& v = impl_->voices[static_cast<std::size_t>(vi)];
            if (!v.active)
                continue;

            const double aEnv = v.ampEnv.tick(ampRates, ampS);
            const double mEnv = v.modEnv.tick(modRates, modS);
            if (!v.ampEnv.active()) {
                v.active = false;
                continue;
            }
            v.playedVelocity += velocityCoef * (static_cast<double>(v.velocity) - v.playedVelocity);

            // Live microtuning target refresh + smooth pitch glide (Always or Legato).
            v.targetMidi = impl_->tuning.keyMidi(v.note);
            const bool doGlide = (glideMode == GlideMode::always) || (v.spawnedCount > 0);
            if (doGlide)
                v.currentMidi += glideCoef * (v.targetMidi - v.currentMidi);
            else
                v.currentMidi = v.targetMidi;

            const bool member = impl_->mpeEnabled && !v.isTouch && v.channel >= 2;
            const Params& vp = member ? v.memberParams : played;
            const double vBend = (member ? v.mpeBend * impl_->memberBendRangeSt : 0.0) +
                                 static_cast<double>(expr.pitchBend) * bendRangeSemi;
            const double xOffset = vp[ParamId::cursorX] - played[ParamId::cursorX];
            const double yOffset = vp[ParamId::cursorY] - played[ParamId::cursorY] + (member ? v.slideOffset : 0.0);

            const double baseX =
                v.isTouch ? static_cast<double>(touchX_.load(std::memory_order_relaxed)) : impl_->smCursorX;
            const double baseY =
                v.isTouch ? static_cast<double>(touchY_.load(std::memory_order_relaxed)) : impl_->smCursorY;
            const double vx = std::clamp(baseX + orb.dx + xOffset, 0.01, 0.99);
            const double vy = std::clamp(baseY + orb.dy + yOffset, 0.01, 0.99);
            v.cursorX = vx;
            v.cursorY = vy;

            // Track lowest active MIDI voice for phase-locked Mono Sub Anchor!
            const double effectiveMidi =
                v.currentMidi + 12.0 * std::round(static_cast<double>(played[ParamId::octave])) + vBend;
            if (effectiveMidi < lowestMidi) {
                lowestMidi = effectiveMidi;
                lowestEnv = aEnv * (1.0 - velSens + velSens * v.playedVelocity);
            }

            // Grain scheduler (phase-safe COLA spacing with optional gentle jitter).
            v.spawnCountdown -= 1.0;
            if (v.spawnCountdown <= 0.0) {
                impl_->spawnGrain(v, terrain, vp, vx, vy, vBend);
                const double density = std::clamp(static_cast<double>(vp[ParamId::density]), 1.0, 8.0);
                const double baseGrainSamples =
                    std::clamp(static_cast<double>(vp[ParamId::grainSizeMs]) * 0.001 * impl_->sr, 0.014 * impl_->sr,
                               0.42 * impl_->sr);
                const double jitter = std::clamp(static_cast<double>(vp[ParamId::jitter]), 0.0, 1.0);

                const double baseHop = std::max(64.0, baseGrainSamples / density);
                const double jitScale = (gMode == GrainMode::silk) ? 0.08 : 0.30;
                const double hop = baseHop * (1.0 + jitScale * jitter * impl_->rng.bipolar());
                v.spawnCountdown = std::max(48.0, hop);
            }

            // Sum active extrema-locked grains for this voice.
            double gSumL = 0.0;
            double gSumR = 0.0;
            for (int gi = 0; gi < Voice::kMaxGrains; ++gi) {
                auto& g = v.grains[static_cast<std::size_t>(gi)];
                if (!g.active)
                    continue;
                const double u = g.ageSamples / std::max(1.0, g.lengthSamples);
                if (u >= 1.0) {
                    g.active = false;
                    continue;
                }
                const double w = hba::dsp::adaptiveGrainWindow(u, g.smoothness, g.transientness) * g.gain;
                const double rawL = hba::dsp::readCatmullRom(terrain.left.data(), terrain.frameCount(), g.readPos);
                const double rawR = hba::dsp::readCatmullRom(terrain.right.data(), terrain.frameCount(), g.readPos);

                // Per-grain upward-pitch anti-aliasing smoothing (unity bypass when rate <= 1.05).
                g.aaL += g.aaCoef * (rawL - g.aaL);
                g.aaR += g.aaCoef * (rawR - g.aaR);
                // Continuous stereo width & pan collapse across 0..200% Spread (strictly mono at 0%, hyper-wide at
                // 200%).
                const double mono = 0.5 * (g.aaL + g.aaR);
                const double side = 0.5 * (g.aaL - g.aaR) * impl_->smSpread;
                const double panBlend = std::min(1.0, impl_->smSpread);
                constexpr double kCenterPan = 0.7071067811865476;
                const double effPanL = kCenterPan + panBlend * (g.panL - kCenterPan);
                const double effPanR = kCenterPan + panBlend * (g.panR - kCenterPan);
                const double sigL = (mono + side) * effPanL;
                const double sigR = (mono - side) * effPanR;

                gSumL += sigL * w;
                gSumR += sigR * w;

                // Ping-pong boundary reflection prevents short dropped chops from clamping into a flat DC shelf.
                const double loBound = 2.0;
                const double hiBound = std::max(3.0, static_cast<double>(terrain.frameCount()) - 3.0);
                g.readPos += g.reverse ? -g.rate : g.rate;
                if (g.readPos >= hiBound) {
                    g.readPos = std::max(loBound, hiBound - (g.readPos - hiBound));
                    g.reverse = true;
                } else if (g.readPos <= loBound) {
                    g.readPos = std::min(hiBound, loBound + (loBound - g.readPos));
                    g.reverse = false;
                }
                g.ageSamples += 1.0;
            }

            // Per-voice 23-model Studio Filter (updated every 16 samples -> exact, zero zipper, low CPU).
            if (updateCoefs) {
                const double filtRes = std::clamp(static_cast<double>(vp[ParamId::filterRes]), 0.0, 1.0);
                const double filtShape = std::clamp(static_cast<double>(vp[ParamId::filterShape]), 0.0, 1.0);
                const double filtEnvAmt = std::clamp(static_cast<double>(vp[ParamId::filterEnvAmt]), -1.0, 1.0);
                const double keyTrack = std::clamp(static_cast<double>(vp[ParamId::filterKeyTrack]), 0.0, 1.0);
                const double ktOct = keyTrack * ((effectiveMidi - 60.0) / 12.0);
                const double envOct = filtEnvAmt * 4.8 * mEnv * (0.4 + 0.6 * v.playedVelocity);
                const double pressOct = member ? v.pressureOctaves
                                        : v.mpePressure > 0.0
                                            ? 1.8 * std::max(v.mpePressure, static_cast<double>(expr.pressure))
                                            : 0.0;
                const double cutRatio = member ? static_cast<double>(vp[ParamId::filterCutoff]) / targetCut : 1.0;
                v.cutoffHz =
                    std::clamp(impl_->smCutoff * cutRatio * std::pow(2.0, ktOct + envOct + pressOct), 20.0, 19500.0);
                v.filtCoefs.set({filterModel, v.cutoffHz, filtRes, filtShape}, activeRate);
            }

            double fL = gSumL;
            double fR = gSumR;
            if (osFactor == 1) {
                fL = v.filtL.process(v.filtCoefs, gSumL, -1.0);
                fR = v.filtR.process(v.filtCoefs, gSumR, +1.0);
            } else if (osFactor == 2) {
                std::array<float, 4> bufL{}, bufR{};
                v.os2L.up(static_cast<float>(gSumL), bufL.data());
                v.os2R.up(static_cast<float>(gSumR), bufR.data());
                for (int k = 0; k < 2; ++k) {
                    bufL[static_cast<std::size_t>(k)] =
                        static_cast<float>(v.filtL.process(v.filtCoefs, bufL[static_cast<std::size_t>(k)], -1.0));
                    bufR[static_cast<std::size_t>(k)] =
                        static_cast<float>(v.filtR.process(v.filtCoefs, bufR[static_cast<std::size_t>(k)], +1.0));
                }
                fL = static_cast<double>(v.os2L.down(bufL.data()));
                fR = static_cast<double>(v.os2R.down(bufR.data()));
            } else {
                std::array<float, 4> bufL{}, bufR{};
                v.os4L.up(static_cast<float>(gSumL), bufL.data());
                v.os4R.up(static_cast<float>(gSumR), bufR.data());
                for (int k = 0; k < 4; ++k) {
                    bufL[static_cast<std::size_t>(k)] =
                        static_cast<float>(v.filtL.process(v.filtCoefs, bufL[static_cast<std::size_t>(k)], -1.0));
                    bufR[static_cast<std::size_t>(k)] =
                        static_cast<float>(v.filtR.process(v.filtCoefs, bufR[static_cast<std::size_t>(k)], +1.0));
                }
                fL = static_cast<double>(v.os4L.down(bufL.data()));
                fR = static_cast<double>(v.os4R.down(bufR.data()));
            }

            const double velGain = (1.0 - velSens) + velSens * v.playedVelocity;
            const double voiceGain = aEnv * velGain * 0.62;
            voiceBusL += fL * voiceGain;
            voiceBusR += fR * voiceGain;
        }

        // Lowest-Note Phase-Locked Mono Sub Anchor.
        if (lowestMidi < 500.0) {
            const double octOff = (subOct == SubOctave::down) ? -12.0 : (subOct == SubOctave::up ? 12.0 : 0.0);
            const double subMidi = lowestMidi + octOff;
            if (std::abs(subMidi - impl_->lastSubMidi) > 1.0e-6 ||
                std::abs(impl_->tuning.refPitchHz - impl_->lastSubRefPitch) > 1.0e-6) {
                impl_->lastSubMidi = subMidi;
                impl_->lastSubRefPitch = impl_->tuning.refPitchHz;
                impl_->cachedTargetSubHz = std::clamp(impl_->tuning.pitchToHz(subMidi), 24.0, 260.0);
            }
            impl_->subHz += subGlideCoef * (impl_->cachedTargetSubHz - impl_->subHz);
        }
        impl_->subEnv += subEnvCoef * (lowestEnv - impl_->subEnv);
        impl_->subPhase += hba::dsp::kTwoPi * impl_->subHz / impl_->sr;
        if (impl_->subPhase >= hba::dsp::kTwoPi)
            impl_->subPhase -= hba::dsp::kTwoPi;
        const double subOsc = (std::sin(impl_->subPhase) + 0.06 * std::sin(2.0 * impl_->subPhase)) * impl_->subEnv *
                              impl_->smSubLevel * 0.48;

        // 24 dB/oct Linkwitz-Riley Mono Sub Split: Low (< subSplitHz) vs High (> subSplitHz).
        double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
        impl_->splitL.process(lrCoefs, voiceBusL, loL, hiL);
        impl_->splitR.process(lrCoefs, voiceBusR, loR, hiR);

        // Phase-exact LR4 low-band delay buffer matches HIIR Warmth oversampling delay at 2x (4) and 4x (5).
        impl_->lowDelayL[impl_->lowDelayPos] = loL;
        impl_->lowDelayR[impl_->lowDelayPos] = loR;
        impl_->subDelay[impl_->lowDelayPos] = subOsc;
        double alignedLoL = loL;
        double alignedLoR = loR;
        double alignedSub = subOsc;

        // Analytic RMS-compensated ADAA2 Warmth on upper band only, matched to active 1x/2x/4x HIIR oversampling!
        if (osFactor == 1) {
            if (impl_->smWarmth > 1.0e-4) {
                const double drive = 1.0 + 4.8 * impl_->smWarmth;
                const double comp = 1.0 / (1.0 + 0.58 * impl_->smWarmth);
                const double satL = impl_->warmthL.process(hiL * drive) * comp;
                const double satR = impl_->warmthR.process(hiR * drive) * comp;
                hiL += impl_->smWarmth * (satL - hiL);
                hiR += impl_->smWarmth * (satR - hiR);
            }
        } else {
            const bool is4x = (osFactor >= 4);
            auto& wOsL = is4x ? impl_->warmOs4L : impl_->warmOs2L;
            auto& wOsR = is4x ? impl_->warmOs4R : impl_->warmOs2R;
            const std::size_t dly = static_cast<std::size_t>(wOsL.latencySamples());
            const std::size_t rIdx = (impl_->lowDelayPos - dly) & 7u;
            alignedLoL = impl_->lowDelayL[rIdx];
            alignedLoR = impl_->lowDelayR[rIdx];
            alignedSub = impl_->subDelay[rIdx];

            std::array<float, 4> uL{}, uR{};
            wOsL.up(static_cast<float>(hiL), uL.data());
            wOsR.up(static_cast<float>(hiR), uR.data());
            if (impl_->smWarmth > 1.0e-4) {
                const double drive = 1.0 + 4.8 * impl_->smWarmth;
                const double comp = 1.0 / (1.0 + 0.58 * impl_->smWarmth);
                const int nSub = is4x ? 4 : 2;
                for (int k = 0; k < nSub; ++k) {
                    const double xL = static_cast<double>(uL[static_cast<std::size_t>(k)]);
                    const double xR = static_cast<double>(uR[static_cast<std::size_t>(k)]);
                    const double sL = impl_->warmthL.process(xL * drive) * comp;
                    const double sR = impl_->warmthR.process(xR * drive) * comp;
                    uL[static_cast<std::size_t>(k)] = static_cast<float>(xL + impl_->smWarmth * (sL - xL));
                    uR[static_cast<std::size_t>(k)] = static_cast<float>(xR + impl_->smWarmth * (sR - xR));
                }
            }
            hiL = static_cast<double>(wOsL.down(uL.data()));
            hiR = static_cast<double>(wOsR.down(uR.data()));
        }
        impl_->lowDelayPos = (impl_->lowDelayPos + 1u) & 7u;

        // 8x8 Kronecker Unitary Diffusion Halo strictly on the upper band (> subSplitHz)!
        double haloL = 0.0, haloR = 0.0;
        if (impl_->smHaloMix >= 1.0e-5 || targetHalo >= 1.0e-5 || !impl_->halo.isQuiet())
            impl_->halo.process(hiL, hiR, haloShim, haloL, haloR);
        if (std::abs(impl_->smHaloMix - impl_->lastHaloMixForTrig) > 1.0e-6) {
            impl_->lastHaloMixForTrig = impl_->smHaloMix;
            impl_->cachedDryMix = std::cos(0.5 * hba::dsp::kPi * impl_->smHaloMix);
            impl_->cachedWetMix = std::sin(0.5 * hba::dsp::kPi * impl_->smHaloMix);
        }
        double upL = hiL * impl_->cachedDryMix + haloL * impl_->cachedWetMix;
        double upR = hiR * impl_->cachedDryMix + haloR * impl_->cachedWetMix;

        // Stereo Mid/Side Width strictly on upper band.
        const double mid = 0.5 * (upL + upR);
        const double side = 0.5 * (upL - upR) * haloWidth;
        upL = mid + side;
        upR = mid - side;

        // Recombine Mono-Locked Low Band + Sub Anchor + Upper Stereo Band (phase-aligned across 1x/2x/4x).
        double finalL = 0.0, finalR = 0.0;
        if (subLockOn) {
            // Scrub any post-saturation / post-halo stereo sub bleed below Sub Split with LR4 HP.
            const double cleanUpL = impl_->postSubHpL.process(lrCoefs, upL);
            const double cleanUpR = impl_->postSubHpR.process(lrCoefs, upR);
            const double monoLow = 0.5 * (alignedLoL + alignedLoR) + alignedSub;
            finalL = monoLow + cleanUpL;
            finalR = monoLow + cleanUpR;
        } else {
            finalL = alignedLoL + alignedSub + upL;
            finalR = alignedLoR + alignedSub + upR;
        }

        finalL *= impl_->smOutGain;
        finalR *= impl_->smOutGain;

        // Linked C^2 0-sample output safety ceiling.
        if (limitOn) {
            const double knee = ceilingLin * 0.82;
            const double gLim = hba::dsp::softClipLinked(finalL, finalR, knee, ceilingLin);
            minLimGain = std::min(minLimGain, gLim);
        }

        outL[s] = static_cast<float>(finalL);
        outR[s] = static_cast<float>(finalR);

        blockPeakL = std::max(blockPeakL, std::abs(outL[s]));
        blockPeakR = std::max(blockPeakR, std::abs(outR[s]));

        // Live telemetry measurement (sub correlation + 32-band full-rate spectrum only when UI reads telemetry!).
        if (telemetry) {
            const double sL = impl_->subProbeL.process(subProbeCoefs, finalL);
            const double sR = impl_->subProbeR.process(subProbeCoefs, finalR);
            constexpr double kCorrAlpha = 0.002;
            impl_->subCorrDot += kCorrAlpha * (sL * sR - impl_->subCorrDot);
            impl_->subCorrLL += kCorrAlpha * (sL * sL - impl_->subCorrLL);
            impl_->subCorrRR += kCorrAlpha * (sR * sR - impl_->subCorrRR);

            const double monoSample = 0.5 * (finalL + finalR);
            if (std::abs(monoSample) > 1.0e-7 || impl_->specActive) {
                double maxEnv = 0.0;
                for (int b = 0; b < kTelemetrySpecBins; ++b) {
                    const double bp = impl_->specStates[static_cast<std::size_t>(b)].bandpass(
                        impl_->specCoefs[static_cast<std::size_t>(b)], monoSample);
                    const double mag = std::abs(bp);
                    auto& e = impl_->specEnv[static_cast<std::size_t>(b)];
                    e += (mag > e ? impl_->specAttCoef : impl_->specRelCoef) * (mag - e);
                    maxEnv = std::max(maxEnv, e);
                }
                impl_->specActive = (maxEnv > 1.0e-6);
            }
        }
    }

    if (telemetry) {
        const double denom = std::sqrt(std::max(1.0e-12, impl_->subCorrLL * impl_->subCorrRR));
        impl_->subCorrelation = (denom > 1.0e-7) ? std::clamp(impl_->subCorrDot / denom, -1.0, 1.0) : 1.0;
        const double grDb = (minLimGain < 0.9999) ? (20.0 * std::log10(std::max(1.0e-4, minLimGain))) : 0.0;
        impl_->smoothedLimiterGrDb +=
            (grDb < impl_->smoothedLimiterGrDb ? 0.45 : 0.08) * (grDb - impl_->smoothedLimiterGrDb);

        telemetry->peakL = blockPeakL;
        telemetry->peakR = blockPeakR;
        telemetry->limiterGrDb = static_cast<float>(impl_->smoothedLimiterGrDb);
        telemetry->subCorrelation = static_cast<float>(impl_->subCorrelation);
        telemetry->cursorX = static_cast<float>(impl_->smCursorX);
        telemetry->cursorY = static_cast<float>(impl_->smCursorY);
        telemetry->orbitPhase = static_cast<float>(impl_->orbitPhase);
        telemetry->ampEnvPeak = static_cast<float>(maxAmpEnv);
        telemetry->modEnvPeak = static_cast<float>(maxModEnv);
        telemetry->sampleRate = static_cast<float>(impl_->sr);
        telemetry->oversampling = osFactor;
        telemetry->frozenCell = impl_->freezeCellIndex;
        telemetry->lastMidiNote = impl_->lastMidiNote;
        telemetry->modSends = impl_->lastSends;
        for (std::size_t si = 0; si < kModSourceCount; ++si)
            telemetry->source[si] = static_cast<float>(impl_->modSources[si]);
        telemetry->modulated = Matrix::shown(params, sums);

        for (int m = 0; m < kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(liveMods, m);
            telemetry->modTime[mi] = time;
            telemetry->modPhases[mi] = static_cast<float>(hba::dsp::resolveLanePhase(liveMods, m, laneClock));
            telemetry->modValues[mi] =
                static_cast<float>(impl_->modSources[static_cast<std::size_t>(modulatorSource(m))]);
            telemetry->modClock[mi] = time.mode == ModMode::freeRun      ? laneClock.freeSec
                                      : time.mode == ModMode::freeRetrig ? laneClock.noteSec
                                      : time.mode == ModMode::sync       ? laneClock.hostPpq
                                                                         : laneClock.notePpq;
        }

        // Fill active voice orbs & active grain dots for luminous Voronoi tendrils!
        const auto mIdx = static_cast<std::size_t>(std::clamp<int>(static_cast<int>(mapMode), 0, 2));
        int activeV = 0;
        std::uint64_t newestAge = 0u;
        telemetry->effectiveCutoffHz = static_cast<float>(impl_->smCutoff);
        int grainCursor = 0;
        double heroGrainStart = 0.0;
        double heroGrainLen =
            std::clamp(static_cast<double>(played[ParamId::grainSizeMs]) * 0.001 * impl_->sr, 256.0, 0.36 * impl_->sr);
        double heroSmooth = static_cast<double>(played[ParamId::smoothness]);
        double heroTrans = 0.0;

        for (int vi = 0; vi < Impl::kMaxVoices; ++vi) {
            const auto& v = impl_->voices[static_cast<std::size_t>(vi)];
            auto& orbOut = telemetry->voices[static_cast<std::size_t>(vi)];
            orbOut.active = v.active;
            if (!v.active)
                continue;
            ++activeV;
            if (v.age > newestAge) {
                newestAge = v.age;
                telemetry->effectiveCutoffHz = static_cast<float>(v.cutoffHz);
            }
            orbOut.midiNote = static_cast<int>(std::lround(v.currentMidi));
            orbOut.x = static_cast<float>(v.cursorX);
            orbOut.y = static_cast<float>(v.cursorY);
            orbOut.env = static_cast<float>(v.ampEnv.level());
            orbOut.pitchHz = static_cast<float>(impl_->tuning.pitchToHz(v.currentMidi));

            for (int gi = 0; gi < Voice::kMaxGrains && grainCursor < kTelemetryMaxGrains; ++gi) {
                const auto& g = v.grains[static_cast<std::size_t>(gi)];
                if (!g.active || g.cellIndex < 0 || g.cellIndex >= terrain.cellCount)
                    continue;
                const auto& site = terrain.cells[static_cast<std::size_t>(g.cellIndex)].maps[mIdx];
                const double u = std::clamp(g.ageSamples / std::max(1.0, g.lengthSamples), 0.0, 1.0);
                const double w = hba::dsp::adaptiveGrainWindow(u, g.smoothness, g.transientness);
                auto& dot = telemetry->grains[static_cast<std::size_t>(grainCursor++)];
                dot.cellIndex = g.cellIndex;
                dot.x = site.x;
                dot.y = site.y;
                dot.amp = static_cast<float>(std::clamp(w * v.ampEnv.level(), 0.0, 1.0));
                dot.timeNorm = static_cast<float>(
                    std::clamp(g.readPos / std::max(1.0, static_cast<double>(terrain.frameCount())), 0.0, 1.0));
                dot.shimmer = g.isShimmer;

                if (grainCursor == 1) {
                    heroGrainStart = std::max(0.0, g.readPos - (g.reverse ? 0.0 : g.ageSamples * g.rate));
                    heroGrainLen = g.lengthSamples * g.rate;
                    heroSmooth = g.smoothness;
                    heroTrans = g.transientness;
                }
            }
        }
        if (grainCursor == 0 && terrain.valid()) {
            const OrbitPoint orbNow = evaluateOrbit(orbitShape, impl_->orbitPhase, orbDepth);
            const int heroCell = terrain.nearestCell(std::clamp(impl_->smCursorX + orbNow.dx, 0.01, 0.99),
                                                     std::clamp(impl_->smCursorY + orbNow.dy, 0.01, 0.99), mapMode);
            if (heroCell >= 0 && heroCell < terrain.cellCount) {
                const auto& hc = terrain.cells[static_cast<std::size_t>(heroCell)];
                heroGrainStart = hc.startSample;
                heroTrans = static_cast<double>(hc.transientness);
            }
        }
        telemetry->activeVoices = activeV;
        telemetry->activeGrainCount = grainCursor;
        telemetry->active = (activeV > 0) || (blockPeakL > 1.0e-4f) || (blockPeakR > 1.0e-4f);

        // Fill zoomed grain waveform + active adaptive window curve for the Grain Prism display!
        for (int k = 0; k < kTelemetryWavePts; ++k) {
            const double u = static_cast<double>(k) / static_cast<double>(kTelemetryWavePts - 1);
            const double pos = heroGrainStart + u * heroGrainLen;
            telemetry->grainWave[static_cast<std::size_t>(k)] =
                terrain.valid()
                    ? static_cast<float>(hba::dsp::readCatmullRom(terrain.mono.data(), terrain.frameCount(), pos))
                    : 0.0f;
            telemetry->grainWindow[static_cast<std::size_t>(k)] =
                static_cast<float>(hba::dsp::adaptiveGrainWindow(u, heroSmooth, heroTrans));
        }

        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const double db = 20.0 * std::log10(std::max(1.0e-5, impl_->specEnv[static_cast<std::size_t>(b)] * 4.5));
            telemetry->spectrum[static_cast<std::size_t>(b)] =
                static_cast<float>(std::clamp((db + 66.0) / 66.0, 0.0, 1.0));
        }
    }
}

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    // Routes can hold the release and Halo open, so read them where they ring the longest.
    const Params p = Matrix::ends(params, routes).second;
    // expCoefFromMs decays -20 dB per ampRelease (-ln(10)); 4.8x covers -96 dBFS (the envelope frees itself at 1e-5).
    const double ampRelSec = static_cast<double>(p[ParamId::ampRelease]) * 0.001 * 4.8;
    const double haloMix = static_cast<double>(p[ParamId::haloMix]);
    const double haloSec = (haloMix > 1.0e-3) ? (static_cast<double>(p[ParamId::haloDecay]) * 0.001 * 1.65) : 0.0;
    return ampRelSec + haloSec + 0.08;
}

double Engine::probeFilterMagnitude(const Params& params, double hz) const noexcept {
    const auto model = filterModelAt(params.choice(ParamId::filterModel));
    const double cutHz = std::clamp(static_cast<double>(params[ParamId::filterCutoff]), 20.0, 18000.0);
    const double res = std::clamp(static_cast<double>(params[ParamId::filterRes]), 0.0, 1.0);
    const double shape = std::clamp(static_cast<double>(params[ParamId::filterShape]), 0.0, 1.0);
    const auto rate = hba::dsp::FilterRate::make(sampleRate_);
    hba::dsp::FilterCoefs coefs;
    coefs.set({model, cutHz, res, shape}, rate);
    return std::abs(hba::dsp::filterResponse(coefs, hz));
}

} // namespace ts
