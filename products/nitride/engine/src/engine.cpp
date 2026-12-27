// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Nitride 12-voice polyphonic Wavetable / Thru-Zero FM & Dual Nonlinear-Filter Engine.
#include "hl/engine.h"

#include "hl/preset.h"
#include "hl/wavetables.h"

#include <hba/core/motion.h>
#include <hba/dsp/adsr.h>
#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/dual_filter.h>
#include <hba/dsp/ensemble_space.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/log_spectrum.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/random.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/voice_allocator.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace hl {

using hba::dsp::HadamardCrystalEcho;
using hba::dsp::nextPow2Clamped;
using hba::dsp::StereoPhaser6;
using hba::dsp::SymphonicEnsemble;
using hba::dsp::dual::DualFilterChannel;

namespace {

inline constexpr int kAudition = hba::dsp::MemberNotes::kAudition;
inline constexpr int kMaxUnison = 5;
inline constexpr int kControlBlock = 32;

// Precomputed 32-sample chunk rates for the envelopes (avoids per-sample std::exp() across voices).
struct AdsrCoefs {
    hba::dsp::AdsrRates rates{};
    double sus = 0.7;
};

inline AdsrCoefs makeAdsrCoefs(double sr, double atkMs, double decMs, double sus,
                               double relMs) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sr);
    AdsrCoefs c{};
    c.rates.attack = 1.0 - std::exp(-1.6094379124341003 / (std::max(0.0008, atkMs * 0.001) * fs));
    c.rates.decay = 1.0 - std::exp(-4.605170185988091 / (std::max(0.005, decMs * 0.001) * fs));
    c.sus = std::clamp(sus, 0.0, 1.0);
    c.rates.follow = 1.0 - std::exp(-1.0 / (0.015 * fs));
    c.rates.release = 1.0 - std::exp(-6.907755278982137 / (std::max(0.005, relMs * 0.001) * fs));
    return c;
}

// A crisp curved attack aimed at 1.25 (reaching 1.0 in ln 5 time constants), a decay that lands on the sustain level,
// and a release that lets go at -80 dB.
inline constexpr hba::dsp::AdsrShape kEnvShape{.attackAim = 1.25, .snapToSustain = true, .freeLevel = 1.0e-4};

// What each Strike mode takes of the white noise, so that the factory presets sit at the level they are voiced for.
constexpr double strikeNoiseLevel(StrikeMode mode) noexcept {
    switch (mode) {
    case StrikeMode::mallet:
        return 0.86;
    case StrikeMode::pluck:
        return 0.76;
    case StrikeMode::breath:
        return 1.64;
    case StrikeMode::bow:
        return 1.06;
    case StrikeMode::lfsrAir:
        return 0.95;
    case StrikeMode::tine:
    case StrikeMode::count:
        break;
    }
    return 0.0;
}

struct StrikeCoefs {
    double tone = 0.5;
    double envDecay = 0.999;
    double attack = 0.002;
    double noise = 1.0; // the white noise's level: the same power per hertz at every rate
    double lpA = 0.9;
    hba::dsp::SvfCoefs band{};
};

StrikeCoefs makeStrikeCoefs(StrikeMode mode, double sr, double tone01, double decayMs) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sr);
    StrikeCoefs c{};
    c.tone = std::clamp(tone01, 0.0, 1.0);
    c.noise = strikeNoiseLevel(mode) * hba::dsp::noiseRateScale(fs);
    const auto lowpassPole = [fs](double hz) noexcept HBA_NONBLOCKING {
        return std::exp(-kTwoPi * std::min(hz, 0.42 * fs) / fs);
    };
    if (mode == StrikeMode::lfsrAir) {
        c.lpA = lowpassPole(350.0 * std::exp2(5.5 * c.tone));
        return c;
    }
    const double decSec = std::max(0.004, decayMs * 0.001);
    c.envDecay = std::exp(-5.5 / (decSec * fs));
    if (mode == StrikeMode::pluck) {
        c.lpA = lowpassPole(900.0 * std::exp2(4.2 * c.tone));
    } else if (mode == StrikeMode::breath) {
        c.attack = 1.0 - std::exp(-1.0 / (0.008 * fs));
        c.band = hba::dsp::SvfCoefs::make(800.0 * std::exp2(3.6 * c.tone), 1.0 / 0.35, fs);
    } else if (mode == StrikeMode::bow) {
        c.attack = 1.0 - std::exp(-1.0 / (0.025 * fs));
        c.band = hba::dsp::SvfCoefs::make(1200.0 * std::exp2(3.0 * c.tone), 1.0 / 0.55, fs);
    }
    return c;
}

// The echo's delay: a division of the beat when it follows the tempo, else its own time.
double echoDelaySeconds(bool sync, int div, double timeMs, double bpm) noexcept HBA_NONBLOCKING {
    return sync ? (kEchoDivQuarters[static_cast<std::size_t>(div)] * (60.0 / bpm))
                : (std::clamp(timeMs, 40.0, 1200.0) * 0.001);
}

// The first voice's Strike noise: what a single note plays and the Strike picture draws.
inline constexpr std::uint32_t kStrikeSeed = 0x13579Bu;

// Micro-transient Strike Exciter over white noise.
struct StrikeExciter {
    hba::dsp::XorShift32 rng{0x5A3C91u};
    double env = 0.0;
    double attackEnv = 0.0;
    double struck = 0.8; // the velocity of the note that struck this burst, which it rings out at
    double phase1 = 0.0;
    double phase2 = 0.0;
    double lpState = 0.0;
    hba::dsp::SvfState band{};
    // Mallet's and Tine's two partials for this base-rate sample: their gain, mix and frequencies. tone() plays them.
    double toneGain = 0.0;
    double toneMix = 0.5;
    double toneHz1 = 0.0;
    double toneHz2 = 0.0;

    void reset(std::uint32_t seed) noexcept HBA_NONBLOCKING {
        rng.seed(seed);
        env = 0.0;
        struck = 0.8;
        attackEnv = 0.0;
        phase1 = 0.0;
        phase2 = 0.0;
        lpState = 0.0;
        band.reset();
        toneGain = 0.0;
    }

    void trigger(double velocity) noexcept HBA_NONBLOCKING {
        struck = velocity;
        env = 1.0;
        attackEnv = 0.0;
        phase1 = 0.0;
        phase2 = 0.0;
    }

    // Once a base-rate sample: the burst's envelope and its noise. The pitched partials are tone()'s, read at the
    // oversampled rate: held across the oversampled samples they would reach the filters as a staircase, whose
    // images above the base Nyquist the shaper folds back as tones that belong to no partial. Air has no burst: it
    // blows for as long as the voice sounds, at the velocity the voice plays.
    double tick(StrikeMode mode, double sr, double pitchHz, const StrikeCoefs& c,
                double playedVelocity) noexcept HBA_NONBLOCKING {
        const double fs = std::max(8000.0, sr);
        const double velScale =
            0.35 + 0.65 * std::clamp(mode == StrikeMode::lfsrAir ? playedVelocity : struck, 0.0, 1.0);
        toneGain = 0.0;

        if (mode == StrikeMode::lfsrAir) {
            const double noise = rng.nextBipolar() * c.noise;
            lpState = (1.0 - c.lpA) * noise + c.lpA * lpState;
            const double hp = noise - lpState;
            return (lpState * (1.0 - c.tone) + hp * (0.65 + 0.35 * c.tone)) * 0.42 * velScale;
        }

        if (env <= 1.0e-5)
            return 0.0;

        const double noise = rng.nextBipolar() * c.noise;
        env *= c.envDecay;
        if (env < 1.0e-5)
            env = 0.0;

        switch (mode) {
        case StrikeMode::mallet: {
            toneHz1 = std::min(pitchHz * (2.2 + 1.2 * c.tone), 0.42 * fs);
            toneHz2 = std::min(pitchHz * (4.8 + 1.8 * c.tone), 0.42 * fs);
            toneMix = 0.65;
            toneGain = env * 0.85 * velScale;
            return noise * env * env * 0.45 * 0.85 * velScale;
        }
        case StrikeMode::tine: {
            toneHz1 = std::min(pitchHz * (5.0 + 4.0 * c.tone), 0.42 * fs);
            toneHz2 = std::min(pitchHz * (9.0 + 5.0 * c.tone), 0.42 * fs);
            toneMix = 0.62;
            toneGain = env * 0.78 * velScale;
            return 0.0;
        }
        case StrikeMode::pluck: {
            lpState = (1.0 - c.lpA) * noise + c.lpA * lpState;
            return lpState * env * 1.15 * velScale;
        }
        case StrikeMode::breath:
        case StrikeMode::bow: {
            attackEnv += (1.0 - attackEnv) * c.attack;
            return band.bandpass(c.band, noise) * env * attackEnv * velScale;
        }
        case StrikeMode::lfsrAir:
        case StrikeMode::count:
        default:
            return 0.0;
        }
    }

    // Once an oversampled sample: the two partials tick() set, as sines at that rate.
    double tone(double oversampledRate) noexcept HBA_NONBLOCKING {
        if (toneGain <= 0.0)
            return 0.0;
        phase1 = wrapPhase01(phase1 + toneHz1 / oversampledRate);
        phase2 = wrapPhase01(phase2 + toneHz2 / oversampledRate);
        return (toneMix * std::sin(kTwoPi * phase1) + (1.0 - toneMix) * std::sin(kTwoPi * phase2)) * toneGain;
    }
};

// Per-voice 1-pole smoothed hot parameters (seeded on noteOn so attack transients have zero lag).
struct VoiceSmooth {
    bool init = false;
    double oscAPos = 0.0;
    double oscAWarp = 0.0;
    double oscALevel = 0.85;
    double oscAPanL = 1.0;
    double oscAPanR = 1.0;
    double oscBFmAmt = 0.0;
    double oscBRingAmt = 0.0;
    double oscBLevel = 0.0;
    double oscBFb = 0.0;
    double strikeLevel = 0.0;
    double logF1Cut = 11.89;
    double f1Res = 0.24;
    double f1Shape = 0.35;
    double f1EnvAmt = 0.32;
    double f1FmAmt = 0.0;
    double driveAmt = 0.18;
    double logF2Cut = 12.89;
    double f2Res = 0.16;
    double f2Shape = 0.20;
    double f2EnvAmt = 0.12;
    double filtBalance = 0.0;
    double subLevel = 0.0;
};

struct Voice {
    bool active = false;
    bool held = false;
    bool sustained = false;
    int midiNote = 60;
    int memberChannel = 1;
    std::uint64_t age = 0;
    float velocity = 0.8f;
    double playedVelocity = 0.8; // a fresh note's own; one that carries the voice on is eased to
    float voiceRnd = 0.0f;     // deterministic per-voice bipolar offset in [-1, 1]
    float notePressure = 0.0f; // per-note polyphonic aftertouch in [0, 1]

    double targetPitch = 60.0;
    double currentPitch = 60.0;
    double effectiveF1Hz = 0.0; // before Audio FM, which swings around it
    double effectiveF2Hz = 0.0;

    std::array<double, kMaxUnison> phaseA{};
    double phaseB = 0.0;
    double phaseSub = 0.0;
    OscBState oscB;

    hba::dsp::Adsr ampEnv{kEnvShape};
    hba::dsp::Adsr fltEnv{kEnvShape};
    hba::dsp::Adsr modEnv{kEnvShape};
    StrikeExciter strike;
    VoiceSmooth sm;

    DualFilterChannel filterL;
    DualFilterChannel filterR;

    void reset(int idx) noexcept HBA_NONBLOCKING {
        active = false;
        held = false;
        sustained = false;
        midiNote = 60;
        memberChannel = 1;
        age = 0;
        velocity = 0.8f;
        playedVelocity = 0.8;
        notePressure = 0.0f;
        // Golden-ratio distributed per-voice spread in [-1, 1] for subtle organic stereo/timbre life.
        const double g = std::fmod(static_cast<double>(idx + 1) * 0.6180339887498949, 1.0);
        voiceRnd = static_cast<float>(2.0 * g - 1.0);
        targetPitch = 60.0;
        currentPitch = 60.0;
        for (auto& x : phaseA)
            x = 0.0;
        phaseB = 0.0;
        phaseSub = 0.0;
        oscB = {};
        ampEnv.reset();
        fltEnv.reset();
        modEnv.reset();
        strike.reset(kStrikeSeed + static_cast<std::uint32_t>(idx) * 0x2468Au);
        sm = {};
        filterL.reset();
        filterR.reset();
    }
};

// Symmetrical stereo detune & pan layouts for 1, 2, 3, and 5 unison voices.
constexpr std::array<std::array<double, kMaxUnison>, 4> kUnisonDetuneTable{{
    {0.0, 0.0, 0.0, 0.0, 0.0},
    {-1.0, +1.0, 0.0, 0.0, 0.0},
    {-1.0, 0.0, +1.0, 0.0, 0.0},
    {-1.0, -0.48, 0.0, +0.48, +1.0},
}};
constexpr std::array<std::array<double, kMaxUnison>, 4> kUnisonPanTable{{
    {0.0, 0.0, 0.0, 0.0, 0.0},
    {-0.65, +0.65, 0.0, 0.0, 0.0},
    {-0.75, 0.0, +0.75, 0.0, 0.0},
    {-0.85, -0.42, 0.0, +0.42, +0.85},
}};

} // namespace

struct Engine::Impl {
    const WavetableBank* bank = nullptr;
    const OscBSettled* settledOscB = nullptr;
    double sampleRate = 48000.0;
    std::atomic<double> lastBpm{120.0};
    std::atomic<int> osOverride{0};
    int activeOs = 2;

    std::array<Voice, kMaxVoices> voices{};
    std::vector<float> combPool;
    int combStride = 0;
    hba::dsp::MemberNotes monoStack{};
    std::uint64_t noteCounter = 0;
    int lastMidiNote = 60;
    bool hasLastNote = false;
    hba::dsp::MemberPedals pedals{};
    VoiceMode lastVoiceMode = VoiceMode::poly;
    GlideMode lastGlideMode = GlideMode::legato;
    hba::dsp::TuningTable tuning = hba::dsp::TuningTable::equal12();

    // Per-MPE-member-channel expression (channels 1..16; bend in semitones)
    float memberBendRangeSt = 48.0f;
    std::array<float, 17> chBendSt{};
    std::array<float, 17> chPress{};
    std::array<float, 17> chSlide{};

    // Lock-free bit-packed touch-play payload: [active:1 | chord:2 | midi:7]
    static std::uint64_t packTouch(bool active, int midiNote, int chordMode) noexcept HBA_NONBLOCKING {
        const auto a = static_cast<std::uint64_t>(active ? 1u : 0u);
        const auto c = static_cast<std::uint64_t>(std::clamp(chordMode, 0, 3));
        const auto n = static_cast<std::uint64_t>(std::clamp(midiNote, 24, 96));
        return a | (c << 1) | (n << 3);
    }

    std::atomic<std::uint64_t> touchPacked{packTouch(false, 60, 0)};
    bool touchWasActive = false;
    int lastTouchChordMode = -1;
    std::array<int, 4> touchNotes{-1, -1, -1, -1};
    int touchNoteCount = 0;

    // Modulation matrix & Motion state
    ModRoutes routes = defaultRoutes();
    ModCurves modCurves = defaultModCurves();
    ModSourceValues modSources{};
    hba::dsp::LaneClock laneClock{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};
    double internalPpq = 0.0;
    double freeClockSec = 0.0;
    double motionScale = 1.0;

    // Oversampling decimators (pre-initialized in prepare() for 2x and 4x)
    hba::dsp::Decimator decim2L, decim2R;
    hba::dsp::Decimator decim4L, decim4R;

    // Output Space chain
    SymphonicEnsemble ensemble;
    StereoPhaser6 phaser;
    HadamardCrystalEcho echo;

    // Output DC blocker, Space mix & output gain smoothers
    double dcPrevInL = 0.0, dcPrevOutL = 0.0;
    double dcPrevInR = 0.0, dcPrevOutR = 0.0;
    double smoothOutGain = 1.0;
    double smoothChorusMix = 0.0;
    double smoothPhaserMix = 0.0;
    double smoothEchoMix = 0.0;
    bool spaceSmoothInit = false;

    // Live telemetry buffers
    hba::dsp::LogSpectrum<kTelemetrySpecBins> spectrum;
    TelemetrySnapshot telemetry{};
    std::array<float, kTelemetryWavePts> waveRingL{};
    std::array<float, kTelemetryWavePts> waveRingR{};
    int waveWrite = 0;
    int waveDecim = 0;

    void prepare(double sr) {
        bank = &wavetableBank();
        settledOscB = &oscBSettled();
        sampleRate = std::clamp(std::isfinite(sr) ? sr : 48000.0, 8000.0, 768000.0);
        const int needComb = static_cast<int>(std::ceil((sampleRate * 4.0) / 24.0)) + 16;
        combStride = nextPow2Clamped(needComb, 2048, kCombMaxDelay);
        combPool.assign(static_cast<std::size_t>(kMaxVoices * 4) * static_cast<std::size_t>(combStride), 0.0f);
        for (int i = 0; i < kMaxVoices; ++i) {
            float* base = combPool.data() + static_cast<std::size_t>(i * 4) * static_cast<std::size_t>(combStride);
            auto& v = voices[static_cast<std::size_t>(i)];
            v.filterL.bindCombBuffers(base, base + combStride, combStride);
            v.filterR.bindCombBuffers(base + 2 * combStride, base + 3 * combStride, combStride);
        }
        ensemble.prepare(sampleRate);
        echo.prepare(sampleRate);
        decim2L.prepare(2);
        decim2R.prepare(2);
        decim4L.prepare(4);
        decim4R.prepare(4);
        spectrum.prepare(sampleRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kMaxVoices; ++i)
            voices[static_cast<std::size_t>(i)].reset(i);
        monoStack.clear();
        noteCounter = 0;
        hasLastNote = false;
        pedals = {};
        for (auto& x : chBendSt)
            x = 0.0f;
        for (auto& x : chPress)
            x = 0.0f;
        for (auto& x : chSlide)
            x = 0.0f;
        // What the editor holds is its own to let go of, so touchPacked stays and the chord starts again.
        touchWasActive = false;
        lastTouchChordMode = -1;
        touchNoteCount = 0;
        for (auto& x : touchNotes)
            x = -1;
        for (auto& x : modSources)
            x = 0.0;
        laneClock = {};
        modPlayback = {};
        internalPpq = 0.0;
        freeClockSec = 0.0;
        decim2L.reset();
        decim2R.reset();
        decim4L.reset();
        decim4R.reset();
        ensemble.reset();
        phaser.reset();
        echo.reset();
        dcPrevInL = dcPrevOutL = dcPrevInR = dcPrevOutR = 0.0;
        smoothChorusMix = 0.0;
        smoothPhaserMix = 0.0;
        smoothEchoMix = 0.0;
        spaceSmoothInit = false;
        spectrum.reset();
        for (auto& x : waveRingL)
            x = 0.0f;
        for (auto& x : waveRingR)
            x = 0.0f;
        waveWrite = 0;
        waveDecim = 0;
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
    }

    int allocateVoice(int midiNote, int memberChannel) noexcept HBA_NONBLOCKING {
        return static_cast<int>(hba::dsp::chooseVoice(
            voices,
            [&](const Voice& v) { return v.active && v.midiNote == midiNote && v.memberChannel == memberChannel; },
            [](const Voice& v) { return !v.active; },
            // Released voices before held ones, the quietest first, then the oldest.
            [](const Voice& v) {
                return (v.held ? 1000.0 : 0.0) + v.ampEnv.level() * 100.0 + static_cast<double>(v.age) * 1.0e-6;
            }));
    }

    void triggerVoice(int idx, int midiNote, float velocity, int memberChannel, bool legatoSlide, bool shouldGlide,
                      double glideFromPitch) noexcept HBA_NONBLOCKING {
        auto& v = voices[static_cast<std::size_t>(idx)];
        const bool wasActive = v.active;
        v.active = true;
        v.held = true;
        v.sustained = false;
        v.midiNote = midiNote;
        v.memberChannel = std::clamp(memberChannel, kAudition, 16);
        v.velocity = std::clamp(velocity, 0.01f, 1.0f);
        v.notePressure = 0.0f;
        v.age = ++noteCounter;
        v.targetPitch = tuning.keyMidi(midiNote);
        v.currentPitch = shouldGlide ? glideFromPitch : v.targetPitch;
        if (!wasActive || !legatoSlide) {
            if (!wasActive) {
                // Golden-ratio initial unison phases so polyphonic attacks never comb-cancel.
                for (int u = 0; u < kMaxUnison; ++u) {
                    const double seed = static_cast<double>(idx * 7 + u * 13) * 0.6180339887498949;
                    v.phaseA[static_cast<std::size_t>(u)] = wrapPhase01(seed);
                }
                v.phaseB = 0.0;
                v.phaseSub = 0.0;
                v.oscB = {};
                v.sm.init = false;
                v.playedVelocity = static_cast<double>(v.velocity);
                v.filterL.reset();
                v.filterR.reset();
            }
            v.ampEnv.trigger();
            v.fltEnv.trigger();
            v.modEnv.trigger();
            v.strike.trigger(static_cast<double>(v.velocity));
        }
        lastMidiNote = midiNote;
        hasLastNote = true;
        laneClock.noteSec = 0.0;
        laneClock.notePpq = 0.0;
        laneClock.releasePpq = -1.0;
        ++laneClock.seed;
    }

    // MIDI lets go of the keyboard's notes, or of one member's. The Touch Play chord is the editor's, so it plays on
    // unless `keepAudition` is false.
    void releaseAll(bool keepAudition, int member = 0) noexcept HBA_NONBLOCKING {
        if (keepAudition)
            monoStack.clearMidi(member);
        else
            monoStack.clear();
        bool stillHeld = false;
        for (auto& v : voices) {
            if (keepAudition && v.active) {
                if (v.memberChannel == kAudition || (member && v.memberChannel != member)) {
                    stillHeld |= v.held || v.sustained;
                    continue;
                }
                if (lastVoiceMode != VoiceMode::poly && &v == &voices[0] && returnToHeld(lastVoiceMode)) {
                    stillHeld = true;
                    continue;
                }
            }
            v.held = false;
            v.sustained = false;
            v.ampEnv.release();
            v.fltEnv.release();
            v.modEnv.release();
        }
        if (!stillHeld)
            laneClock.releasePpq = laneClock.notePpq;
    }

    // Poly keeps a held key on its own voice, Mono and Legato in the note stack, so a key pressed in one is never
    // lifted in the other: crossing between them lets every note go. A latched Touch Play chord starts again in the
    // new mode.
    void setVoiceMode(VoiceMode mode) noexcept HBA_NONBLOCKING {
        const bool crossed = (mode == VoiceMode::poly) != (lastVoiceMode == VoiceMode::poly);
        lastVoiceMode = mode;
        if (!crossed)
            return;
        releaseAll(false);
        touchWasActive = false;
        touchNoteCount = 0;
        for (auto& note : touchNotes)
            note = -1;
    }

    void noteOn(int midiNote, float velocity, int memberChannel, VoiceMode vMode,
                GlideMode gMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        if (!tuning.isMapped(note))
            return;
        const int ch = std::clamp(memberChannel, kAudition, 16);
        if (vMode == VoiceMode::poly) {
            const int idx = allocateVoice(note, ch);
            const bool shouldGlide = (gMode == GlideMode::always) && hasLastNote;
            triggerVoice(idx, note, velocity, ch, /*legatoSlide=*/false, shouldGlide, tuning.keyMidi(lastMidiNote));
            return;
        }

        const bool hadHeld = monoStack.top().note >= 0;
        monoStack.push(note, ch, std::clamp(velocity, 0.01f, 1.0f));
        auto& v0 = voices[0];
        const bool legatoNoRetrig = (vMode == VoiceMode::legato) && hadHeld && v0.active;
        const bool shouldGlide = ((gMode == GlideMode::always) && hasLastNote) || (hadHeld && v0.active);
        const double glideFrom = v0.active ? v0.currentPitch : tuning.keyMidi(lastMidiNote);
        triggerVoice(0, note, velocity, ch, legatoNoRetrig, shouldGlide, glideFrom);
    }

    void applySustain(bool down, int member = 0) noexcept HBA_NONBLOCKING {
        if (pedals.set(down, member)) {
            bool releasedAny = false;
            bool anyHeld = false;
            for (auto& v : voices) {
                if (v.active && v.sustained && !pedals.holds(v.memberChannel)) {
                    v.sustained = false;
                    if (!v.held) {
                        v.ampEnv.release();
                        v.fltEnv.release();
                        v.modEnv.release();
                        releasedAny = true;
                    }
                }
                if (v.active && (v.held || v.sustained))
                    anyHeld = true;
            }
            if (releasedAny && !anyHeld && laneClock.releasePpq < 0.0)
                laneClock.releasePpq = laneClock.notePpq;
        }
    }

    bool returnToHeld(VoiceMode mode) noexcept HBA_NONBLOCKING {
        const auto key = monoStack.top();
        if (key.note < 0)
            return false;
        auto& v = voices[0];
        v.midiNote = key.note;
        v.targetPitch = tuning.keyMidi(key.note);
        v.held = true;
        v.sustained = false;
        if (key.channel != 1 || v.memberChannel != 1)
            v.velocity = key.velocity;
        v.memberChannel = key.channel;
        v.notePressure = key.channel > 1 ? key.pressure : 0.0f;
        if (mode == VoiceMode::mono) {
            v.ampEnv.trigger();
            v.modEnv.trigger();
            v.fltEnv.trigger();
            v.strike.trigger(static_cast<double>(v.velocity));
        }
        return true;
    }

    void noteOff(int midiNote, int memberChannel, VoiceMode vMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = std::clamp(memberChannel, kAudition, 16);
        if (vMode != VoiceMode::poly) {
            monoStack.release(note, ch);
            auto& v0 = voices[0];
            if (!v0.held || note != v0.midiNote || ch != v0.memberChannel || returnToHeld(vMode))
                return;
            if (pedals.holds(ch)) {
                voices[0].held = false;
                voices[0].sustained = true;
            } else {
                voices[0].held = false;
                voices[0].ampEnv.release();
                voices[0].fltEnv.release();
                voices[0].modEnv.release();
                if (laneClock.releasePpq < 0.0)
                    laneClock.releasePpq = laneClock.notePpq;
            }
            return;
        }

        bool anyHeld = false;
        for (auto& v : voices) {
            if (v.active && v.midiNote == note && v.memberChannel == ch) {
                v.held = false;
                if (pedals.holds(ch)) {
                    v.sustained = true;
                } else {
                    v.ampEnv.release();
                    v.fltEnv.release();
                    v.modEnv.release();
                }
            }
            if (v.active && (v.held || v.sustained))
                anyHeld = true;
        }
        if (!anyHeld && laneClock.releasePpq < 0.0)
            laneClock.releasePpq = laneClock.notePpq;
    }

    void syncTouchPlay(VoiceMode vMode, GlideMode gMode) noexcept HBA_NONBLOCKING {
        const std::uint64_t packed = touchPacked.load(std::memory_order_acquire);
        const bool touchActive = (packed & 1u) != 0u;
        const int touchChordMode = static_cast<int>((packed >> 1) & 3u);
        const int touchMidiNote = static_cast<int>((packed >> 3) & 0x7fu);

        auto releaseTouch = [&]() noexcept {
            for (int i = 0; i < touchNoteCount; ++i) {
                if (touchNotes[static_cast<std::size_t>(i)] >= 0)
                    noteOff(touchNotes[static_cast<std::size_t>(i)], kAudition, vMode);
            }
            touchNoteCount = 0;
            for (auto& x : touchNotes)
                x = -1;
        };

        if (touchActive && (!touchWasActive || touchChordMode != lastTouchChordMode)) {
            if (touchWasActive)
                releaseTouch();
            constexpr std::array<std::array<int, 4>, 4> kChords{{
                {0, -1, -1, -1}, // Single note
                {0, 3, 7, 10},   // Minor 7th (lush keys/pad)
                {0, 4, 7, 11},   // Major 7th (crystalline glass)
                {0, 7, 12, 14},  // Open 5th + 9th (wide ambient)
            }};
            const auto& intervals = kChords[static_cast<std::size_t>(std::clamp(touchChordMode, 0, 3))];
            touchNoteCount = 0;
            for (int off : intervals) {
                if (off < 0)
                    break;
                const int n = std::clamp(touchMidiNote + off, 24, 96);
                touchNotes[static_cast<std::size_t>(touchNoteCount++)] = n;
                noteOn(n, 0.80f, kAudition, vMode, gMode);
                if (vMode != VoiceMode::poly)
                    break;
            }
            touchWasActive = true;
            lastTouchChordMode = touchChordMode;
        } else if (!touchActive && touchWasActive) {
            releaseTouch();
            touchWasActive = false;
            lastTouchChordMode = -1;
        }
    }

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (numSamples <= 0 || outL == nullptr || outR == nullptr || bank == nullptr)
            return;

        applySustain(expression.sustain);

        const auto vMode = static_cast<VoiceMode>(params.choice(ParamId::voiceMode));
        const auto gMode = static_cast<GlideMode>(params.choice(ParamId::glideMode));
        setVoiceMode(vMode);
        lastGlideMode = gMode;
        tuning.setRefPitch(static_cast<double>(params[ParamId::refPitch]));
        syncTouchPlay(vMode, gMode);

        // Select oversampling factor (1x, 2x, 4x)
        const int qChoice = params.choice(ParamId::quality);
        const int ov = osOverride.load(std::memory_order_relaxed);
        const int desiredOs = (ov > 0) ? ov : kQualityFactors[static_cast<std::size_t>(qChoice)];
        const int os = (desiredOs == 4) ? 4 : (desiredOs == 2 ? 2 : 1);
        if (os != activeOs) {
            decim2L.reset();
            decim2R.reset();
            decim4L.reset();
            decim4R.reset();
            // Flush active Comb buffers when oversampling rate changes so stale delay samples do not pitch-jump.
            for (auto& v : voices) {
                if (v.filterL.f1.combDirty)
                    v.filterL.f1.reset();
                if (v.filterL.f2.combDirty)
                    v.filterL.f2.reset();
                if (v.filterR.f1.combDirty)
                    v.filterR.f1.reset();
                if (v.filterR.f2.combDirty)
                    v.filterR.f2.reset();
            }
            activeOs = os;
        }

        const double osSr = sampleRate * static_cast<double>(os);
        const double bpm =
            (transport.bpm >= 20.0 && transport.bpm <= 400.0 && std::isfinite(transport.bpm)) ? transport.bpm : 120.0;
        lastBpm.store(bpm, std::memory_order_relaxed);
        const double beatsPerSample = bpm / (60.0 * sampleRate);
        if (transport.playing)
            internalPpq = transport.ppq;

        // Pre-populate block-constant modulation sources (macros, wheel, global bend/pressure/slide)
        for (int m = 0; m < kMacroCount; ++m)
            modSources[static_cast<std::size_t>(macroSource(m))] = params[macroParam(m)];
        modSources[static_cast<std::size_t>(ModSource::wheel)] = expression.modWheel;
        modSources[static_cast<std::size_t>(ModSource::bend)] = expression.pitchBend;
        modSources[static_cast<std::size_t>(ModSource::pressure)] = expression.pressure;
        modSources[static_cast<std::size_t>(ModSource::slide)] = expression.slide;

        // Check whether any active route references per-voice sources (envelopes, velocity, key, bend, pressure,
        // slide).
        auto isPerVoiceSrc = [](ModSource s) noexcept -> bool {
            return s == ModSource::fltEnv || s == ModSource::modEnv || s == ModSource::vel || s == ModSource::key ||
                   s == ModSource::voiceRnd || s == ModSource::bend || s == ModSource::pressure ||
                   s == ModSource::slide;
        };
        bool hasVoiceRoutes = false;
        for (const auto& r : routes) {
            if (r.active() && (isPerVoiceSrc(r.source) || (r.scaled() && isPerVoiceSrc(r.via)))) {
                hasVoiceRoutes = true;
                break;
            }
        }

        double peakAmpEnv = 0.0;
        double peakFltEnv = 0.0;
        double peakModEnv = 0.0;

        const int oscATable = params.wavetableIndex();
        const auto oscAMod = static_cast<OscModMode>(params.choice(ParamId::oscAModMode));
        const int uniIdx = params.choice(ParamId::unisonVoices);
        const int uniCount = kUnisonCounts[static_cast<std::size_t>(uniIdx)];
        const double uniGain = 1.0 / std::sqrt(static_cast<double>(uniCount));
        const auto oscBShape = static_cast<OscBShape>(params.choice(ParamId::oscBShape));
        const bool ratioMode = params.on(ParamId::oscBRatioMode);
        const auto strikeMode = static_cast<StrikeMode>(params.choice(ParamId::strikeMode));
        const auto f1Model = filt1ModelAt(params.choice(ParamId::filt1Model));
        const auto f2Model = filt2ModelAt(params.choice(ParamId::filt2Model));
        const auto filtRouting = static_cast<FilterRouting>(params.choice(ParamId::filtRouting));
        const auto driveMode = static_cast<DriveMode>(params.choice(ParamId::driveMode));
        const bool gainComp = params.on(ParamId::filtGainComp);
        const bool echoSync = params.on(ParamId::echoSync);
        const int echoDiv = params.choice(ParamId::echoDiv);
        const bool limitOn = params.on(ParamId::limit);
        const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));
        const double bendRangeSt =
            static_cast<double>(kBendSemitones[static_cast<std::size_t>(params.choice(ParamId::bendRange))]);
        const double octShiftSt = 12.0 * std::round(static_cast<double>(params[ParamId::octave]));

        float blockPeakL = 0.0f;
        float blockPeakR = 0.0f;
        double sumSqL = 0.0, sumSqR = 0.0, sumProdLR = 0.0;
        double worstGr = 1.0;
        double strikePeak = 0.0;

        ModConfigs lastLiveMods{};
        ModSums lastSums{};
        Params modParams = params;
        const double gainAlpha = 1.0 - std::exp(-1.0 / (0.005 * sampleRate));
        const double paramAlpha = 1.0 - std::exp(-1.0 / (0.0015 * sampleRate));
        const double velocityCoef = hba::dsp::onePoleCoef(0.003, 1.0 / sampleRate);
        const double oscAOctMult = oscAOctaveMultiplier(params[ParamId::oscAOctave]);
        const double dcCoeff = 1.0 - (kTwoPi * 12.0 / sampleRate);

        std::array<double, kMaxUnison> uniPanL{};
        std::array<double, kMaxUnison> uniPanR{};
        for (int u = 0; u < uniCount; ++u) {
            const double upan = kUnisonPanTable[static_cast<std::size_t>(uniIdx)][static_cast<std::size_t>(u)];
            const double uAng = (0.5 + 0.40 * upan) * (0.5 * kPi);
            uniPanL[static_cast<std::size_t>(u)] = 1.4142135623730951 * std::cos(uAng);
            uniPanR[static_cast<std::size_t>(u)] = 1.4142135623730951 * std::sin(uAng);
        }

        struct VoiceChunkParams {
            double oscAPos = 0.0;
            double oscAWarp = 0.0;
            double oscALevel = 0.85;
            double oscAPanL = 1.0;
            double oscAPanR = 1.0;
            double uniDetuneCents = 0.0;
            double oscBMult = 1.0;
            double oscBFmAmt = 0.0;
            double oscBRingAmt = 0.0;
            double oscBLevel = 0.0;
            double oscBFb = 0.0;
            double strikeLevel = 0.0;
            StrikeCoefs strikeCoefs{};
            double f1CutoffBase = 3800.0;
            double logF1Cut = 11.89;
            double f1Res = 0.24;
            double f1Shape = 0.35;
            double f1EnvAmt = 0.32;
            double f1FmAmt = 0.0;
            double f1KeyTrack = 0.65;
            double driveAmt = 0.18;
            double f2CutoffBase = 7600.0;
            double logF2Cut = 12.89;
            double f2Res = 0.16;
            double f2Shape = 0.20;
            double f2EnvAmt = 0.12;
            double f2KeyTrack = 0.50;
            double filtBalance = 0.0;
            double subLevel = 0.0;
            double velToFilt = 0.35;
        };

        auto fillVoiceChunk = [&](const ModSums& sums) noexcept HBA_NONBLOCKING -> VoiceChunkParams {
            auto vm = [&](ParamId id) noexcept HBA_NONBLOCKING -> double { return Matrix::moved(params, sums, id); };
            VoiceChunkParams vp{};
            vp.oscAPos = std::clamp(vm(ParamId::oscAPos), 0.0, 1.0);
            vp.oscAWarp = std::clamp(vm(ParamId::oscAWarp), -1.0, 1.0);
            vp.oscALevel = std::clamp(vm(ParamId::oscALevel), 0.0, 1.0);
            const double pan = std::clamp(vm(ParamId::oscAPan), -1.0, 1.0);
            const double panAngle = (pan + 1.0) * 0.25 * kPi;
            vp.oscAPanL = std::cos(panAngle) * 1.4142135623730951;
            vp.oscAPanR = std::sin(panAngle) * 1.4142135623730951;
            vp.uniDetuneCents = 34.0 * std::clamp(vm(ParamId::unisonDetune), 0.0, 1.0);
            vp.oscBMult = oscBFreqMultiplier(vm(ParamId::oscBPitch), vm(ParamId::oscBFine), ratioMode);
            vp.oscBFmAmt = std::clamp(vm(ParamId::oscBFmAmt), 0.0, 1.0);
            vp.oscBRingAmt = std::clamp(vm(ParamId::oscBRingAmt), 0.0, 1.0);
            vp.oscBLevel = std::clamp(vm(ParamId::oscBLevel), 0.0, 1.0);
            vp.oscBFb = std::clamp(vm(ParamId::oscBFeedback), 0.0, 1.0);
            vp.strikeLevel = std::clamp(vm(ParamId::strikeLevel), 0.0, 1.0);
            const double strikeTone = std::clamp(vm(ParamId::strikeTone), 0.0, 1.0);
            const double strikeDecay = std::clamp(vm(ParamId::strikeDecay), 5.0, 500.0);
            vp.strikeCoefs = makeStrikeCoefs(strikeMode, sampleRate, strikeTone, strikeDecay);
            vp.f1CutoffBase = std::clamp(vm(ParamId::filt1Cutoff), 20.0, 20000.0);
            vp.logF1Cut = std::log2(vp.f1CutoffBase);
            vp.f1Res = std::clamp(vm(ParamId::filt1Res), 0.0, 1.0);
            vp.f1Shape = std::clamp(vm(ParamId::filt1Shape), 0.0, 1.0);
            vp.f1EnvAmt = std::clamp(vm(ParamId::filt1EnvAmt), -1.0, 1.0);
            vp.f1FmAmt = std::clamp(vm(ParamId::filt1FmAmt), 0.0, 1.0);
            vp.f1KeyTrack = std::clamp(vm(ParamId::filt1KeyTrack), 0.0, 1.0);
            vp.driveAmt = std::clamp(vm(ParamId::driveAmt), 0.0, 1.0);
            vp.f2CutoffBase = std::clamp(vm(ParamId::filt2Cutoff), 20.0, 20000.0);
            vp.logF2Cut = std::log2(vp.f2CutoffBase);
            vp.f2Res = std::clamp(vm(ParamId::filt2Res), 0.0, 1.0);
            vp.f2Shape = std::clamp(vm(ParamId::filt2Shape), 0.0, 1.0);
            vp.f2EnvAmt = std::clamp(vm(ParamId::filt2EnvAmt), -1.0, 1.0);
            vp.f2KeyTrack = std::clamp(vm(ParamId::filt2KeyTrack), 0.0, 1.0);
            vp.filtBalance = std::clamp(vm(ParamId::filtBalance), -1.0, 1.0);
            vp.subLevel = std::clamp(vm(ParamId::subLevel), 0.0, 1.0);
            vp.velToFilt = std::clamp(vm(ParamId::velToFilt), 0.0, 1.0);
            return vp;
        };

        // What a voice's own sources read: its envelopes, key and velocity, and its member channel's expression.
        auto fillVoiceSources = [&](const Voice& v, ModSourceValues& dst) noexcept HBA_NONBLOCKING {
            const auto ch = static_cast<std::size_t>(v.memberChannel);
            const bool member = v.memberChannel > 1;
            dst[static_cast<std::size_t>(ModSource::fltEnv)] = v.fltEnv.level();
            dst[static_cast<std::size_t>(ModSource::modEnv)] = v.modEnv.level();
            dst[static_cast<std::size_t>(ModSource::key)] = std::clamp((v.currentPitch - 60.0) / 48.0, -1.0, 1.0);
            dst[static_cast<std::size_t>(ModSource::vel)] = v.playedVelocity;
            dst[static_cast<std::size_t>(ModSource::voiceRnd)] = v.voiceRnd;
            dst[static_cast<std::size_t>(ModSource::pressure)] =
                std::max(expression.pressure, std::max(member ? chPress[ch] : 0.0f, v.notePressure));
            dst[static_cast<std::size_t>(ModSource::slide)] =
                member ? std::clamp(expression.slide + chSlide[ch], -1.0f, 1.0f) : expression.slide;
            dst[static_cast<std::size_t>(ModSource::bend)] =
                member ? std::clamp(static_cast<double>(expression.pitchBend) +
                                        static_cast<double>(chBendSt[ch]) /
                                            std::max(1.0, static_cast<double>(memberBendRangeSt)),
                                    -1.0, 1.0)
                       : static_cast<double>(expression.pitchBend);
        };

        int pos = 0;
        while (pos < numSamples) {
            const int chunk = std::min(kControlBlock, numSamples - pos);

            // Refresh lead-voice sources every 32-sample control chunk and clear envelopes when idle.
            int leadVoice = -1;
            std::uint64_t newestAge = 0;
            for (int i = 0; i < kMaxVoices; ++i) {
                const auto& v = voices[static_cast<std::size_t>(i)];
                if (v.active && v.age >= newestAge) {
                    newestAge = v.age;
                    leadVoice = i;
                }
            }
            if (leadVoice >= 0) {
                fillVoiceSources(voices[static_cast<std::size_t>(leadVoice)], modSources);
            } else {
                modSources[static_cast<std::size_t>(ModSource::fltEnv)] = 0.0;
                modSources[static_cast<std::size_t>(ModSource::modEnv)] = 0.0;
                modSources[static_cast<std::size_t>(ModSource::pressure)] = expression.pressure;
                modSources[static_cast<std::size_t>(ModSource::slide)] = expression.slide;
                modSources[static_cast<std::size_t>(ModSource::bend)] = expression.pitchBend;
            }

            // Advance Motion clock & evaluate all 4 Motion modulators + matrix sums once per control sub-block.
            laneClock.hostPpq =
                transport.playing ? (transport.ppq + beatsPerSample * static_cast<double>(pos)) : internalPpq;
            laneClock.freeSec = freeClockSec;
            lastLiveMods = hba::core::runModulators<MotionTraits>(params, routes, modCurves, laneClock, modSources,
                                                                  motionScale, &modPlayback);
            lastSums = Matrix::sums(routes, modSources);

            auto mv = [&](ParamId id) noexcept HBA_NONBLOCKING -> double {
                return Matrix::moved(params, lastSums, id);
            };

            const VoiceChunkParams leadChunk = fillVoiceChunk(lastSums);
            std::array<VoiceChunkParams, kMaxVoices> voiceChunk{};
            for (int vi = 0; vi < kMaxVoices; ++vi) {
                const auto& v = voices[static_cast<std::size_t>(vi)];
                if (!v.active)
                    continue;
                if (!hasVoiceRoutes || vi == leadVoice) {
                    voiceChunk[static_cast<std::size_t>(vi)] = leadChunk;
                } else {
                    ModSourceValues vs = modSources;
                    fillVoiceSources(v, vs);
                    const ModSums vSums = Matrix::sums(routes, vs);
                    voiceChunk[static_cast<std::size_t>(vi)] = fillVoiceChunk(vSums);
                }
            }

            const AdsrCoefs ampCoefs = makeAdsrCoefs(sampleRate, mv(ParamId::ampAttack), mv(ParamId::ampDecay),
                                                     mv(ParamId::ampSustain), mv(ParamId::ampRelease));
            const AdsrCoefs fltCoefs = makeAdsrCoefs(sampleRate, mv(ParamId::fltAttack), mv(ParamId::fltDecay),
                                                     mv(ParamId::fltSustain), mv(ParamId::fltRelease));
            const AdsrCoefs modCoefs = makeAdsrCoefs(sampleRate, mv(ParamId::modAttack), mv(ParamId::modDecay),
                                                     mv(ParamId::modSustain), mv(ParamId::modRelease));
            const double velToAmp = std::clamp(mv(ParamId::velToAmp), 0.0, 1.0);
            const double glideMs = std::max(0.0, mv(ParamId::glideMs));
            // Reaches 90% of target interval in glideMs (matches UI glideGraph 1 - exp(-2.302585 * t / time)).
            const double glideCoef =
                (glideMs < 0.25) ? 1.0 : (1.0 - std::exp(-2.3025850929940459 / (glideMs * 0.001 * sampleRate)));

            std::array<std::array<double, kMaxUnison>, kMaxVoices> uniDetuneMult{};
            for (int vi = 0; vi < kMaxVoices; ++vi) {
                if (!voices[static_cast<std::size_t>(vi)].active)
                    continue;
                const double detCents = voiceChunk[static_cast<std::size_t>(vi)].uniDetuneCents;
                for (int u = 0; u < uniCount; ++u) {
                    const double ct =
                        kUnisonDetuneTable[static_cast<std::size_t>(uniIdx)][static_cast<std::size_t>(u)] * detCents;
                    uniDetuneMult[static_cast<std::size_t>(vi)][static_cast<std::size_t>(u)] =
                        (uniCount > 1 && std::abs(ct) > 1.0e-6) ? std::exp2(ct / 1200.0) : 1.0;
                }
            }

            const double chorusMix = std::clamp(mv(ParamId::chorusMix), 0.0, 1.0);
            const double chorusDepth = std::clamp(mv(ParamId::chorusDepth), 0.0, 1.0);
            const double chorusRate = std::clamp(mv(ParamId::chorusRate), 0.05, 5.0);
            const double phaserMix = std::clamp(mv(ParamId::phaserMix), 0.0, 1.0);
            const double phaserRate = std::clamp(mv(ParamId::phaserRate), 0.02, 8.0);
            const double phaserFb = std::clamp(mv(ParamId::phaserFeedback), -0.82, 0.82);
            const double echoMix = std::clamp(mv(ParamId::echoMix), 0.0, 1.0);
            const double echoDiff = std::clamp(mv(ParamId::echoDiffusion), 0.0, 1.0);
            const double echoDamp = std::clamp(mv(ParamId::echoDamp), 0.0, 1.0);
            const double echoFb = HadamardCrystalEcho::decayingFeedback(
                std::clamp(mv(ParamId::echoFeedback), 0.0, 0.90), echoDiff, echoDamp);
            const double echoSec = echoDelaySeconds(echoSync, echoDiv, mv(ParamId::echoTime), bpm);
            const double targetOutGain = hba::dsp::dbToGain(mv(ParamId::outputGain));
            if (!spaceSmoothInit) {
                smoothChorusMix = chorusMix;
                smoothPhaserMix = phaserMix;
                smoothEchoMix = echoMix;
                smoothOutGain = targetOutGain;
                spaceSmoothInit = true;
            }

            // Record effective modulated values for telemetry
            if (pos + chunk >= numSamples) {
                for (std::size_t pi = 0; pi < kParamCount; ++pi)
                    modParams.values[pi] =
                        static_cast<float>(Matrix::moved(params, lastSums, static_cast<ParamId>(pi)));
                telemetry.effectivePos = static_cast<float>(leadChunk.oscAPos);
                telemetry.effectiveWarp = static_cast<float>(leadChunk.oscAWarp);
                telemetry.effectiveFm = static_cast<float>(leadChunk.oscBFmAmt);
                telemetry.effectiveF1Hz = static_cast<float>(leadChunk.f1CutoffBase);
                telemetry.effectiveF2Hz = static_cast<float>(leadChunk.f2CutoffBase);
            }

            // Process chunk samples
            for (int n = 0; n < chunk; ++n) {
                std::array<float, 4> osBufL{};
                std::array<float, 4> osBufR{};

                // Step base-rate voice envelopes, parameter smoothers & pitch glide once per base sample
                std::array<double, kMaxVoices> vAmp{};
                std::array<double, kMaxVoices> vPitchHz{};
                std::array<double, kMaxVoices> vAHertz{};
                std::array<double, kMaxVoices> vIncB{};
                std::array<double, kMaxVoices> vF1BaseHz{};
                std::array<double, kMaxVoices> vF2Hz{};
                std::array<double, kMaxVoices> vStrike{};
                std::array<double, kMaxVoices> vStrikeLevel{};

                const double masterBendSt = expression.hasMasterBendSt
                                                ? static_cast<double>(expression.masterBendSt)
                                                : static_cast<double>(expression.pitchBend) * bendRangeSt;

                int activeNow = 0;
                for (int vi = 0; vi < kMaxVoices; ++vi) {
                    auto& v = voices[static_cast<std::size_t>(vi)];
                    if (!v.active)
                        continue;

                    const double ae = v.ampEnv.tick(ampCoefs.rates, ampCoefs.sus);
                    const double fe = v.fltEnv.tick(fltCoefs.rates, fltCoefs.sus);
                    const double me = v.modEnv.tick(modCoefs.rates, modCoefs.sus);
                    if (!v.ampEnv.active()) {
                        v.active = false;
                        continue;
                    }
                    v.playedVelocity += velocityCoef * (static_cast<double>(v.velocity) - v.playedVelocity);
                    ++activeNow;
                    v.targetPitch = tuning.keyMidi(v.midiNote);
                    v.currentPitch += (v.targetPitch - v.currentPitch) * glideCoef;

                    const double memberBendSt =
                        (v.memberChannel > 1) ? static_cast<double>(chBendSt[static_cast<std::size_t>(v.memberChannel)])
                                              : 0.0;
                    const double glideDelta = v.currentPitch - v.targetPitch;
                    const double hz =
                        tuning.noteToHz(v.midiNote, glideDelta + octShiftSt + masterBendSt + memberBendSt);

                    const double velAmpGain = (1.0 - velToAmp) + velToAmp * v.playedVelocity;
                    const auto& vp = voiceChunk[static_cast<std::size_t>(vi)];
                    if (!v.sm.init) {
                        v.sm.oscAPos = vp.oscAPos;
                        v.sm.oscAWarp = vp.oscAWarp;
                        v.sm.oscALevel = vp.oscALevel;
                        v.sm.oscAPanL = vp.oscAPanL;
                        v.sm.oscAPanR = vp.oscAPanR;
                        v.sm.oscBFmAmt = vp.oscBFmAmt;
                        v.sm.oscBRingAmt = vp.oscBRingAmt;
                        v.sm.oscBLevel = vp.oscBLevel;
                        v.sm.oscBFb = vp.oscBFb;
                        v.sm.strikeLevel = vp.strikeLevel;
                        v.sm.logF1Cut = vp.logF1Cut;
                        v.sm.f1Res = vp.f1Res;
                        v.sm.f1Shape = vp.f1Shape;
                        v.sm.f1EnvAmt = vp.f1EnvAmt;
                        v.sm.f1FmAmt = vp.f1FmAmt;
                        v.sm.driveAmt = vp.driveAmt;
                        v.sm.logF2Cut = vp.logF2Cut;
                        v.sm.f2Res = vp.f2Res;
                        v.sm.f2Shape = vp.f2Shape;
                        v.sm.f2EnvAmt = vp.f2EnvAmt;
                        v.sm.filtBalance = vp.filtBalance;
                        v.sm.subLevel = vp.subLevel;
                        v.sm.init = true;
                    } else {
                        v.sm.oscAPos += paramAlpha * (vp.oscAPos - v.sm.oscAPos);
                        v.sm.oscAWarp += paramAlpha * (vp.oscAWarp - v.sm.oscAWarp);
                        v.sm.oscALevel += paramAlpha * (vp.oscALevel - v.sm.oscALevel);
                        v.sm.oscAPanL += paramAlpha * (vp.oscAPanL - v.sm.oscAPanL);
                        v.sm.oscAPanR += paramAlpha * (vp.oscAPanR - v.sm.oscAPanR);
                        v.sm.oscBFmAmt += paramAlpha * (vp.oscBFmAmt - v.sm.oscBFmAmt);
                        v.sm.oscBRingAmt += paramAlpha * (vp.oscBRingAmt - v.sm.oscBRingAmt);
                        v.sm.oscBLevel += paramAlpha * (vp.oscBLevel - v.sm.oscBLevel);
                        v.sm.oscBFb += paramAlpha * (vp.oscBFb - v.sm.oscBFb);
                        v.sm.strikeLevel += paramAlpha * (vp.strikeLevel - v.sm.strikeLevel);
                        v.sm.logF1Cut += paramAlpha * (vp.logF1Cut - v.sm.logF1Cut);
                        v.sm.f1Res += paramAlpha * (vp.f1Res - v.sm.f1Res);
                        v.sm.f1Shape += paramAlpha * (vp.f1Shape - v.sm.f1Shape);
                        v.sm.f1EnvAmt += paramAlpha * (vp.f1EnvAmt - v.sm.f1EnvAmt);
                        v.sm.f1FmAmt += paramAlpha * (vp.f1FmAmt - v.sm.f1FmAmt);
                        v.sm.driveAmt += paramAlpha * (vp.driveAmt - v.sm.driveAmt);
                        v.sm.logF2Cut += paramAlpha * (vp.logF2Cut - v.sm.logF2Cut);
                        v.sm.f2Res += paramAlpha * (vp.f2Res - v.sm.f2Res);
                        v.sm.f2Shape += paramAlpha * (vp.f2Shape - v.sm.f2Shape);
                        v.sm.f2EnvAmt += paramAlpha * (vp.f2EnvAmt - v.sm.f2EnvAmt);
                        v.sm.filtBalance += paramAlpha * (vp.filtBalance - v.sm.filtBalance);
                        v.sm.subLevel += paramAlpha * (vp.subLevel - v.sm.subLevel);
                    }

                    const double keyOct = (v.currentPitch - 60.0) / 12.0;
                    const double velOct = vp.velToFilt * (v.playedVelocity - 0.5) * 3.0;
                    vAmp[static_cast<std::size_t>(vi)] = ae * velAmpGain;
                    vPitchHz[static_cast<std::size_t>(vi)] = hz;
                    vAHertz[static_cast<std::size_t>(vi)] = hz * oscAOctMult;
                    vIncB[static_cast<std::size_t>(vi)] = std::min(hz * vp.oscBMult, 0.45 * osSr) / osSr;
                    vF1BaseHz[static_cast<std::size_t>(vi)] =
                        std::exp2(v.sm.logF1Cut + vp.f1KeyTrack * keyOct + v.sm.f1EnvAmt * 5.2 * fe + velOct);
                    vF2Hz[static_cast<std::size_t>(vi)] = std::clamp(
                        std::exp2(v.sm.logF2Cut + vp.f2KeyTrack * keyOct + v.sm.f2EnvAmt * 5.2 * fe + 0.6 * velOct),
                        20.0, 0.44 * osSr);
                    v.effectiveF1Hz = std::clamp(vF1BaseHz[static_cast<std::size_t>(vi)], 20.0, 0.44 * osSr);
                    v.effectiveF2Hz = vF2Hz[static_cast<std::size_t>(vi)];

                    // The burst runs from the note whatever the level, so a level that arrives later finds what is
                    // left of it, not a strike of its own.
                    const double strikeNoise =
                        v.strike.tick(strikeMode, sampleRate, hz, vp.strikeCoefs, v.playedVelocity);
                    if (v.sm.strikeLevel > 1.0e-4) {
                        vStrike[static_cast<std::size_t>(vi)] = strikeNoise * v.sm.strikeLevel;
                        vStrikeLevel[static_cast<std::size_t>(vi)] = v.sm.strikeLevel;
                    }

                    peakAmpEnv = std::max(peakAmpEnv, ae);
                    peakFltEnv = std::max(peakFltEnv, fe);
                    peakModEnv = std::max(peakModEnv, me);
                }

                // Oversampled oscillator + Thru-Zero FM + dual nonlinear filter synthesis
                if (activeNow > 0) {
                    const double voiceTrim = (vMode == VoiceMode::poly) ? 0.34 : 0.42;
                    for (int sub = 0; sub < os; ++sub) {
                        double mixL = 0.0;
                        double mixR = 0.0;

                        for (int vi = 0; vi < kMaxVoices; ++vi) {
                            auto& v = voices[static_cast<std::size_t>(vi)];
                            if (!v.active)
                                continue;

                            const auto& sm = v.sm;
                            const double baseHz = vPitchHz[static_cast<std::size_t>(vi)];
                            const double aHz = vAHertz[static_cast<std::size_t>(vi)];
                            const double incB = vIncB[static_cast<std::size_t>(vi)];

                            // Advance Oscillator B
                            v.phaseB = wrapPhase01(v.phaseB + incB);
                            const auto oscB = tickOscB(v.oscB, *settledOscB, oscBShape, v.phaseB, incB, sm.oscBFb);
                            const double oscBVal = oscB.heard;

                            // Advance Oscillator A (1..5 unison strands) under Osc B's linear FM.
                            const double fmFactor = linearFmFactor(sm.oscBFmAmt, oscB.fm);
                            const auto& detRow = uniDetuneMult[static_cast<std::size_t>(vi)];
                            double sigAL = 0.0;
                            double sigAR = 0.0;
                            for (int u = 0; u < uniCount; ++u) {
                                const double incA = (aHz * detRow[static_cast<std::size_t>(u)]) / osSr;
                                auto& ph = v.phaseA[static_cast<std::size_t>(u)];
                                ph = wrapPhase01(ph + incA * fmFactor);

                                const double modP = applyOscPhaseModWrapped(oscAMod, ph, sm.oscAWarp);
                                const int mip = oscAMipForFm(incA, sm.oscBFmAmt);
                                double s = readWavetableWrapped(*bank, oscATable, sm.oscAPos, modP, mip);
                                s = applyOscAmpMod(oscAMod, s, modP, sm.oscAWarp);

                                sigAL += s * uniPanL[static_cast<std::size_t>(u)];
                                sigAR += s * uniPanR[static_cast<std::size_t>(u)];
                            }
                            sigAL *= uniGain;
                            sigAR *= uniGain;

                            // Balanced Ring Mod between Osc A and Osc B
                            if (sm.oscBRingAmt > 1.0e-4) {
                                sigAL = ringModulate(sigAL, oscBVal, sm.oscBRingAmt);
                                sigAR = ringModulate(sigAR, oscBVal, sm.oscBRingAmt);
                            }

                            // Scale Osc A + Osc B + Strike
                            const double inAL = sigAL * sm.oscALevel * sm.oscAPanL;
                            const double inAR = sigAR * sm.oscALevel * sm.oscAPanR;
                            const double strikeLevel = vStrikeLevel[static_cast<std::size_t>(vi)];
                            const double strike = vStrike[static_cast<std::size_t>(vi)] +
                                                  (strikeLevel > 0.0 ? v.strike.tone(osSr) * strikeLevel : 0.0);
                            strikePeak = std::max(strikePeak, std::abs(strike));
                            const double bAndStrike = oscBVal * sm.oscBLevel + strike;

                            // Filter 1 & Filter 2 cutoff (F2 & non-FM F1 hoisted to base sample rate)
                            const double f1Hz =
                                (sm.f1FmAmt > 1.0e-5)
                                    ? std::clamp(vF1BaseHz[static_cast<std::size_t>(vi)] *
                                                     std::exp2(2.6 * sm.f1FmAmt * oscBVal),
                                                 20.0, 0.44 * osSr)
                                    : std::clamp(vF1BaseHz[static_cast<std::size_t>(vi)], 20.0, 0.44 * osSr);
                            const double f2Hz = vF2Hz[static_cast<std::size_t>(vi)];

                            const FilterSpec sp1{f1Model, f1Hz, sm.f1Res, sm.f1Shape, gainComp};
                            const FilterSpec sp2{f2Model, f2Hz, sm.f2Res, sm.f2Shape, gainComp};

                            double outVL = v.filterL.process(sp1, sp2, filtRouting, sm.filtBalance, driveMode,
                                                             sm.driveAmt, osSr, inAL, bAndStrike);
                            double outVR = v.filterR.process(sp1, sp2, filtRouting, sm.filtBalance, driveMode,
                                                             sm.driveAmt, osSr, inAR, bAndStrike);
                            if (!std::isfinite(outVL) || !std::isfinite(outVR)) {
                                v.filterL.reset();
                                v.filterR.reset();
                                outVL = 0.0;
                                outVR = 0.0;
                            }

                            // Optional clean pitch-locked sine Sub Anchor below the filters
                            if (sm.subLevel > 1.0e-4) {
                                v.phaseSub = wrapPhase01(v.phaseSub + (0.5 * baseHz) / osSr);
                                const double subVal = std::sin(kTwoPi * v.phaseSub) * sm.subLevel * 0.72;
                                outVL += subVal;
                                outVR += subVal;
                            }

                            const double gain = vAmp[static_cast<std::size_t>(vi)] * voiceTrim;
                            mixL += outVL * gain;
                            mixR += outVR * gain;
                        }

                        osBufL[static_cast<std::size_t>(sub)] = static_cast<float>(mixL);
                        osBufR[static_cast<std::size_t>(sub)] = static_cast<float>(mixR);
                    }
                }

                // Decimate back to host sample rate
                double sampleL = static_cast<double>(osBufL[0]);
                double sampleR = static_cast<double>(osBufR[0]);
                if (os == 2) {
                    sampleL = static_cast<double>(decim2L.process(osBufL.data()));
                    sampleR = static_cast<double>(decim2R.process(osBufR.data()));
                } else if (os == 4) {
                    sampleL = static_cast<double>(decim4L.process(osBufL.data()));
                    sampleR = static_cast<double>(decim4R.process(osBufR.data()));
                }

                // Gentle 12 Hz DC blocker to remove asymmetric quartic/FM DC bias before Space FX
                const double cleanL = sampleL - dcPrevInL + dcCoeff * dcPrevOutL;
                dcPrevInL = sampleL;
                dcPrevOutL = cleanL;
                const double cleanR = sampleR - dcPrevInR + dcCoeff * dcPrevOutR;
                dcPrevInR = sampleR;
                dcPrevOutR = cleanR;
                sampleL = cleanL;
                sampleR = cleanR;

                // Output Space chain: Symphonic 3-phase Ensemble -> 6-stage Stereo Phaser -> Hadamard Crystal Echo
                smoothChorusMix += paramAlpha * (chorusMix - smoothChorusMix);
                smoothPhaserMix += paramAlpha * (phaserMix - smoothPhaserMix);
                smoothEchoMix += paramAlpha * (echoMix - smoothEchoMix);
                ensemble.process(sampleRate, smoothChorusMix, chorusDepth, chorusRate, sampleL, sampleR);
                phaser.process(sampleRate, smoothPhaserMix, phaserRate, phaserFb, sampleL, sampleR);
                echo.process(sampleRate, smoothEchoMix, echoSec, echoFb, echoDiff, echoDamp, sampleL, sampleR);

                // Sample-rate-invariant smooth output gain trim (~5 ms)
                smoothOutGain += gainAlpha * (targetOutGain - smoothOutGain);
                sampleL *= smoothOutGain;
                sampleR *= smoothOutGain;

                // Soft protective linked peak limiter
                if (limitOn) {
                    const double gr = hba::dsp::softClipLinked(sampleL, sampleR, 0.82 * ceilingLin, ceilingLin);
                    worstGr = std::min(worstGr, gr);
                }

                if (!std::isfinite(sampleL))
                    sampleL = 0.0;
                if (!std::isfinite(sampleR))
                    sampleR = 0.0;

                const float fL = static_cast<float>(sampleL);
                const float fR = static_cast<float>(sampleR);
                outL[pos + n] = fL;
                outR[pos + n] = fR;

                blockPeakL = std::max(blockPeakL, std::abs(fL));
                blockPeakR = std::max(blockPeakR, std::abs(fR));
                sumSqL += sampleL * sampleL;
                sumSqR += sampleR * sampleR;
                sumProdLR += sampleL * sampleR;

                spectrum.push(0.5f * (fL + fR));
                waveDecim = (waveDecim + 1) & 3;
                if (waveDecim == 0) {
                    const auto wi = static_cast<std::size_t>(waveWrite);
                    waveRingL[wi] = fL;
                    waveRingR[wi] = fR;
                    waveWrite = (waveWrite + 1) & (kTelemetryWavePts - 1);
                }
            }

            // Advance internal clocks
            const double dtSec = static_cast<double>(chunk) / sampleRate;
            freeClockSec += dtSec;
            internalPpq += beatsPerSample * static_cast<double>(chunk);
            laneClock.noteSec += dtSec;
            laneClock.notePpq += beatsPerSample * static_cast<double>(chunk);

            pos += chunk;
        }

        // Update TelemetrySnapshot (lock-free, no allocation)
        telemetry.peakL = blockPeakL;
        telemetry.peakR = blockPeakR;
        telemetry.limiterGrDb = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, worstGr)));
        const double denomCorr = std::sqrt(sumSqL * sumSqR);
        telemetry.stereoCorr =
            (denomCorr > 1.0e-10) ? static_cast<float>(std::clamp(sumProdLR / denomCorr, -1.0, 1.0)) : 1.0f;

        telemetry.ampEnvPeak = static_cast<float>(peakAmpEnv);
        telemetry.fltEnvPeak = static_cast<float>(peakFltEnv);
        telemetry.modEnvPeak = static_cast<float>(peakModEnv);
        telemetry.strikeActivity = static_cast<float>(std::clamp(strikePeak * 2.0, 0.0, 1.0));

        int activeCount = 0;
        const Voice* newest = nullptr;
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto& v = voices[static_cast<std::size_t>(i)];
            auto& tv = telemetry.voices[static_cast<std::size_t>(i)];
            tv.active = v.active;
            tv.midiNote = v.midiNote;
            tv.ampEnv = static_cast<float>(v.ampEnv.level());
            tv.fltEnv = static_cast<float>(v.fltEnv.level());
            if (v.active) {
                ++activeCount;
                if (newest == nullptr || v.age > newest->age)
                    newest = &v;
            }
        }
        if (newest != nullptr) {
            telemetry.effectiveF1Hz = static_cast<float>(newest->effectiveF1Hz);
            telemetry.effectiveF2Hz = static_cast<float>(newest->effectiveF2Hz);
        }
        telemetry.activeVoices = activeCount;
        telemetry.active = (activeCount > 0) || (blockPeakL > 1.0e-4f) || (blockPeakR > 1.0e-4f);
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.oversampling = activeOs;
        telemetry.bpm = static_cast<float>(bpm);
        telemetry.spectrum = spectrum.smoothed;
        // Linearize stereo Lissajous waveform oldest -> newest so the scope never draws a wrap-around chord.
        for (int i = 0; i < kTelemetryWavePts; ++i) {
            const auto srcIdx = static_cast<std::size_t>((waveWrite + i) & (kTelemetryWavePts - 1));
            telemetry.outWaveL[static_cast<std::size_t>(i)] = waveRingL[srcIdx];
            telemetry.outWaveR[static_cast<std::size_t>(i)] = waveRingR[srcIdx];
        }
        telemetry.modulated = modParams;

        // Populate Motion modulator telemetry for the UI curves and live playheads
        for (int s = 0; s < kModSourceCount; ++s)
            telemetry.source[static_cast<std::size_t>(s)] = static_cast<float>(modSources[static_cast<std::size_t>(s)]);
        for (int m = 0; m < kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(lastLiveMods, m);
            telemetry.modTime[mi] = time;
            const double ph = hba::dsp::resolveLanePhase(lastLiveMods, m, laneClock);
            telemetry.modPhases[mi] = static_cast<float>(ph);
            telemetry.modClock[mi] = time.mode == hba::dsp::LaneMode::freeRun      ? laneClock.freeSec
                                     : time.mode == hba::dsp::LaneMode::freeRetrig ? laneClock.noteSec
                                     : time.mode == hba::dsp::LaneMode::sync       ? laneClock.hostPpq
                                                                                   : laneClock.notePpq;
            telemetry.modValues[mi] = static_cast<float>(modSources[static_cast<std::size_t>(modulatorSource(m))]);
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {
    impl_->bank = &wavetableBank();
    impl_->settledOscB = &oscBSettled();
}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int) { impl_->prepare(sampleRate); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }

void Engine::setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING {
    impl_->osOverride.store(factor, std::memory_order_relaxed);
}

int Engine::latencyForOversampling(int factor) noexcept HBA_NONBLOCKING {
    if (factor >= 4)
        return 3;
    if (factor >= 2)
        return 2;
    return 0;
}

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept HBA_NONBLOCKING {
    impl_->setVoiceMode(voiceMode);
    impl_->lastGlideMode = glideMode;
}

void Engine::setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING { impl_->tuning = table; }

const hba::dsp::TuningTable& Engine::tuning() const noexcept HBA_NONBLOCKING { return impl_->tuning; }

void Engine::noteOn(int midiNote, float velocity, int memberChannel) noexcept HBA_NONBLOCKING {
    impl_->noteOn(midiNote, velocity, std::clamp(memberChannel, 1, 16), impl_->lastVoiceMode, impl_->lastGlideMode);
}

void Engine::noteOff(int midiNote, int memberChannel, float releaseVelocity) noexcept HBA_NONBLOCKING {
    if (memberChannel >= 2) {
        for (auto& v : impl_->voices)
            if (v.held && v.midiNote == midiNote && v.memberChannel == memberChannel)
                v.ampEnv.setReleaseVelocity(releaseVelocity);
    }
    impl_->noteOff(midiNote, std::clamp(memberChannel, 1, 16), impl_->lastVoiceMode);
}

void Engine::allNotesOff(int member) noexcept HBA_NONBLOCKING { impl_->releaseAll(true, member); }
void Engine::setSustain(bool down, int member) noexcept HBA_NONBLOCKING { impl_->applySustain(down, member); }

void Engine::setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING {
    impl_->memberBendRangeSt = std::clamp(semitones, 1.0f, 96.0f);
}

void Engine::setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    const int ch = std::clamp(channel, 1, 16);
    impl_->chBendSt[static_cast<std::size_t>(ch)] = std::clamp(semitones, -96.0f, 96.0f);
}

void Engine::setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING {
    const int ch = std::clamp(channel, 1, 16);
    impl_->chPress[static_cast<std::size_t>(ch)] = std::clamp(norm01, 0.0f, 1.0f);
}

void Engine::setChannelSlide(int channel, float normMinus1To1) noexcept HBA_NONBLOCKING {
    const int ch = std::clamp(channel, 1, 16);
    impl_->chSlide[static_cast<std::size_t>(ch)] = std::clamp(normMinus1To1, -1.0f, 1.0f);
}

void Engine::setNotePressure(int midiNote, float norm01, int member) noexcept HBA_NONBLOCKING {
    const float pressure = std::clamp(norm01, 0.f, 1.f);
    impl_->monoStack.setPressure(midiNote, pressure, member);
    for (auto& v : impl_->voices)
        if (v.active && v.midiNote == midiNote && v.memberChannel != kAudition &&
            (!member || member == v.memberChannel))
            v.notePressure = pressure;
}

void Engine::clearNotePressures(int member) noexcept HBA_NONBLOCKING {
    impl_->monoStack.clearPressures(member);
    for (auto& v : impl_->voices)
        if (!member || member == v.memberChannel)
            v.notePressure = 0.f;
}

void Engine::clearMemberExpression() noexcept HBA_NONBLOCKING {
    impl_->chBendSt = {};
    impl_->chPress = {};
    impl_->chSlide = {};
    impl_->pedals = {};
    clearNotePressures();
}

void Engine::setTouchPlayState(bool active, int midiNote, int chordMode) noexcept HBA_NONBLOCKING {
    impl_->touchPacked.store(Impl::packTouch(active, midiNote, chordMode), std::memory_order_release);
}

void Engine::process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                     float* outR, int numSamples) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, expression, outL, outR, numSamples);
}

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING {
    // Routes can lengthen the release or the echo after the host has asked, so read them where they ring the longest.
    const auto [low, high] = Matrix::ends(params, routes);
    const double relSec = std::clamp(static_cast<double>(high[ParamId::ampRelease]), 10.0, 10000.0) * 0.001;
    double echoTail = 0.0;
    if (high[ParamId::echoMix] > 0.01f) {
        const double delaySec =
            echoDelaySeconds(params.on(ParamId::echoSync), params.choice(ParamId::echoDiv), high[ParamId::echoTime],
                             impl_->lastBpm.load(std::memory_order_relaxed));
        echoTail = HadamardCrystalEcho::tailSeconds(delaySec, static_cast<double>(high[ParamId::echoFeedback]),
                                                    static_cast<double>(high[ParamId::echoDiffusion]),
                                                    static_cast<double>(low[ParamId::echoDamp]));
    }
    return relSec + echoTail + 0.05;
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

double Engine::measureFilterBlock(const FilterSpec& f1, const FilterSpec& f2, FilterRouting routing, double balance,
                                  double sampleRate, const double* in, double* out, int numSamples) {
    const int needComb = static_cast<int>(std::ceil(std::max(8000.0, sampleRate) / 24.0)) + 16;
    const int stride = nextPow2Clamped(needComb, 2048, kCombMaxDelay);
    std::vector<float> combMem(static_cast<std::size_t>(2 * stride), 0.0f);
    auto ch = std::make_unique<DualFilterChannel>();
    ch->bindCombBuffers(combMem.data(), combMem.data() + stride, stride);
    ch->reset();
    double peak = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        const double inB = (routing == FilterRouting::split) ? in[i] : 0.0;
        const double y = ch->process(f1, f2, routing, balance, DriveMode::clean, 0.0, sampleRate, in[i], inB);
        out[i] = y;
        peak = std::max(peak, std::abs(y));
    }
    return peak;
}

double Engine::measureShaperBlock(DriveMode mode, double drive, const double* in, double* out,
                                  int numSamples) noexcept HBA_NONBLOCKING {
    AdaaShaper shaper;
    shaper.reset();
    double peak = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        const double y = shaper.process(mode, drive, in[i]);
        out[i] = y;
        peak = std::max(peak, std::abs(y));
    }
    return peak;
}

void Engine::measureStrikeBlock(StrikeMode mode, double tone, double decayMs, double pitchHz, double sampleRate,
                                float* out, int numSamples) noexcept HBA_NONBLOCKING {
    const StrikeCoefs coefs =
        makeStrikeCoefs(mode, sampleRate, std::clamp(tone, 0.0, 1.0), std::clamp(decayMs, 5.0, 500.0));
    StrikeExciter strike;
    strike.reset(kStrikeSeed);
    strike.trigger(1.0);
    for (int i = 0; i < numSamples; ++i) {
        const double noise = strike.tick(mode, sampleRate, pitchHz, coefs, 1.0);
        out[i] = static_cast<float>(noise + strike.tone(sampleRate));
    }
}

void Engine::measureEchoBlock(const Params& params, double bpm, double sampleRate, float* left, float* right,
                              int numSamples) {
    // A click this small stays on the straight part of the echo's tanh stages: the picture is its linear response.
    constexpr double kClick = 0.01;
    HadamardCrystalEcho echo;
    echo.prepare(sampleRate);
    const double delaySec =
        echoDelaySeconds(params.on(ParamId::echoSync), params.choice(ParamId::echoDiv), params[ParamId::echoTime], bpm);
    const double diffusion = std::clamp(static_cast<double>(params[ParamId::echoDiffusion]), 0.0, 1.0);
    const double damp = std::clamp(static_cast<double>(params[ParamId::echoDamp]), 0.0, 1.0);
    const double fb = HadamardCrystalEcho::decayingFeedback(
        std::clamp(static_cast<double>(params[ParamId::echoFeedback]), 0.0, 0.90), diffusion, damp);
    for (int i = 0; i < numSamples; ++i) {
        const double dry = i == 0 ? kClick : 0.0;
        double l = dry;
        double r = dry;
        echo.process(sampleRate, 1.0, delaySec, fb, diffusion, damp, l, r);
        left[i] = static_cast<float>((l - dry) / kClick);
        right[i] = static_cast<float>((r - dry) / kClick);
    }
}

} // namespace hl
