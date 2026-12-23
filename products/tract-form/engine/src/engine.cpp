// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tf/engine.h"

#include "tf/preset.h"
#include "listener.h"
#include "oscillator.h"
#include "pattern.h"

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
#include <hba/dsp/voice_allocator.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace tf {

using hba::dsp::HadamardCrystalEcho;
using hba::dsp::nextPow2Clamped;
using hba::dsp::StereoPhaser6;
using hba::dsp::SymphonicEnsemble;
using hba::dsp::dual::DualFilterChannel;

namespace {

inline constexpr int kControlBlock = 32;
inline constexpr int kAudition = hba::dsp::MemberNotes::kAudition;

// How far the host may land from where the last block said it would and still be the same run, as it does when the
// tempo moves inside a block. Behind by more than kJumpBackBeats is a loop or a jump back; ahead by more than
// kJumpBeats is a jump.
inline constexpr double kJumpBackBeats = 1.0 / 64.0;
inline constexpr double kJumpBeats = 0.125;

constexpr bool jumped(double ahead) noexcept HBA_NONBLOCKING { return ahead < -kJumpBackBeats || ahead > kJumpBeats; }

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

// The operators run at host rate. Lift only the nonlinear path and use the
// matching decimator after summing the voices, including the clean fundamental.
struct Lift {
    hba::dsp::Oversampler x2, x4;
    void prepare() {
        x2.prepare(2);
        x4.prepare(4);
    }
    void reset() noexcept HBA_NONBLOCKING {
        x2.reset();
        x4.reset();
    }
    void up(int factor, double x, std::array<float, 4>& out) noexcept HBA_NONBLOCKING {
        if (factor == 1)
            out[0] = static_cast<float>(x);
        else
            (factor == 2 ? x2 : x4).up(static_cast<float>(x), out.data());
    }
};

// Per-voice 1-pole smoothed hot parameters (seeded on noteOn so attack transients have zero lag).
struct VoiceSmooth {
    bool init = false;
    double logF1Cut = 11.89;
    double f1Res = 0.24;
    double f1Shape = 0.35;
    double f1EnvAmt = 0.32;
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
    int sourceNote = 60;
    std::uint64_t age = 0;
    float velocity = 0.8f;
    float voiceRnd = 0.0f;     // deterministic per-voice bipolar offset in [-1, 1]
    float notePressure = 0.0f; // per-note polyphonic aftertouch in [0, 1]

    double effectiveF1Hz = 0.0;
    double effectiveF2Hz = 0.0;
    double targetPitch = 60.0;
    double currentPitch = 60.0;

    Oscillator oscillator;
    std::array<Lift, 4> channels;
    double ageSeconds = 0., fundamental = 0.;

    void resetSource(int seed) noexcept HBA_NONBLOCKING {
        oscillator.reset(seed);
        for (auto& ch : channels)
            ch.reset();
        ageSeconds = fundamental = 0.;
    }

    hba::dsp::Adsr ampEnv{kEnvShape};
    hba::dsp::Adsr fltEnv{kEnvShape};
    hba::dsp::Adsr modEnv{kEnvShape};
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
        notePressure = 0.0f;
        // Golden-ratio distributed per-voice spread in [-1, 1] for subtle organic stereo/timbre life.
        const double g = std::fmod(static_cast<double>(idx + 1) * 0.6180339887498949, 1.0);
        voiceRnd = static_cast<float>(2.0 * g - 1.0);
        targetPitch = 60.0;
        currentPitch = 60.0;
        resetSource(idx + 1);
        ampEnv.reset();
        fltEnv.reset();
        modEnv.reset();
        sm = {};
        filterL.reset();
        filterR.reset();
    }
};

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    std::atomic<double> lastBpm{120.0};
    std::atomic<int> osOverride{0};
    int activeOs = 2;
    std::atomic<bool> dryAudition{false};
    bool playingDry = false;

    std::array<Voice, kMaxVoices> voices{};
    std::vector<float> combPool;
    int combStride = 0;
    hba::dsp::MemberNotes monoStack{};
    Pattern pattern;
    bool hostPlaying = false;
    Fseq sequence = defaultFseq();
    Listener listener;
    int captureLength = -1;
    Capture pending{};
    bool capturePlaying = false;
    std::uint64_t noteCounter = 0;
    int lastMidiNote = 60;
    bool hasLastNote = false;
    hba::dsp::MemberPedals pedals{};
    VoiceMode lastVoiceMode = VoiceMode::poly;
    GlideMode lastGlideMode = GlideMode::legato;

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
    int lastTouchPitch = -1;
    std::array<int, 4> touchNotes{-1, -1, -1, -1};
    int touchNoteCount = 0;

    // Modulation matrix & Motion state
    ModRoutes routes = defaultRoutes();
    ModCurves modCurves = defaultModCurves();
    ModSourceValues modSources{};
    hba::dsp::LaneClock laneClock{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};
    double internalPpq = 0.0;
    double patternPpq = 0.0; // where the Pattern's clock has the host
    double internalBarStart = 0.0;
    double freeClockSec = 0.0;
    double motionScale = 1.0;

    // Oversampling decimators (pre-initialized in prepare() for 2x and 4x)
    hba::dsp::Decimator decim2L, decim2R;
    hba::dsp::Decimator decim4L, decim4R;

    // Output Space chain
    Lift subLift;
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
    struct BlockMeters {
        double peakAmpEnv = 0., peakFltEnv = 0., peakModEnv = 0.;
        float peakL = 0.f, peakR = 0.f;
        double sumSqL = 0., sumSqR = 0., sumProdLR = 0.;
        double worstGr = 1.;
    } meters;
    std::array<float, kTelemetryWavePts> waveRingL{};
    std::array<float, kTelemetryWavePts> waveRingR{};
    int waveWrite = 0;
    int waveDecim = 0;

    void prepare(double sr) {
        sampleRate = std::clamp(std::isfinite(sr) ? sr : 48000.0, 8000.0, 768000.0);
        const int needComb = static_cast<int>(std::ceil((sampleRate * 4.0) / 24.0)) + 16;
        combStride = nextPow2Clamped(needComb, 2048, kCombMaxDelay);
        combPool.assign(static_cast<std::size_t>(kMaxVoices * 4) * static_cast<std::size_t>(combStride), 0.0f);
        for (int i = 0; i < kMaxVoices; ++i) {
            float* base = combPool.data() + static_cast<std::size_t>(i * 4) * static_cast<std::size_t>(combStride);
            auto& v = voices[static_cast<std::size_t>(i)];
            for (auto& ch : v.channels)
                ch.prepare();
            v.filterL.bindCombBuffers(base, base + combStride, combStride);
            v.filterR.bindCombBuffers(base + 2 * combStride, base + 3 * combStride, combStride);
        }
        subLift.prepare();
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
        pattern.reset();
        hostPlaying = false;
        listener.reset();
        captureLength = -1;
        capturePlaying = false;
        pending.clear();
        subLift.reset();
        noteCounter = 0;
        hasLastNote = false;
        clearMemberControllers();
        touchPacked.store(packTouch(false, 60, 0), std::memory_order_release);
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
        patternPpq = 0.0;
        internalBarStart = 0.0;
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
        meters = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
    }

    void clearMemberControllers() noexcept HBA_NONBLOCKING {
        pedals = {};
        for (auto& value : chBendSt)
            value = 0.f;
        for (auto& value : chSlide)
            value = 0.f;
        for (auto& value : chPress)
            value = 0.f;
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
        v.midiNote = v.sourceNote = midiNote;
        v.memberChannel = memberChannel;
        v.velocity = std::clamp(velocity, 0.01f, 1.0f);
        v.notePressure = 0.0f;
        v.age = ++noteCounter;
        v.targetPitch = static_cast<double>(midiNote);
        if (shouldGlide) {
            if (!wasActive)
                v.currentPitch = glideFromPitch;
        } else {
            v.currentPitch = static_cast<double>(midiNote);
        }
        if (!wasActive || !legatoSlide) {
            if (!wasActive) {
                v.resetSource(idx + 1);
                v.sm.init = false;
                v.filterL.reset();
                v.filterR.reset();
            }
            v.ageSeconds = 0.;
            v.ampEnv.trigger();
            v.fltEnv.trigger();
            v.modEnv.trigger();
        }
        lastMidiNote = midiNote;
        hasLastNote = true;
        laneClock.noteSec = 0.0;
        laneClock.notePpq = 0.0;
        laneClock.releasePpq = -1.0;
        ++laneClock.seed;
    }

    int noteOn(int midiNote, float velocity, int memberChannel, VoiceMode vMode,
               GlideMode gMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = memberChannel;
        if (vMode == VoiceMode::poly) {
            const int idx = allocateVoice(note, ch);
            const bool shouldGlide = (gMode == GlideMode::always) && hasLastNote;
            triggerVoice(idx, note, velocity, ch, /*legatoSlide=*/false, shouldGlide,
                         static_cast<double>(lastMidiNote));
            return idx;
        }

        // Mono / Legato mode uses voice 0 with NoteStack memory.
        const bool hadHeld = monoStack.top().note >= 0;
        monoStack.push(note, ch, std::clamp(velocity, 0.01f, 1.0f));
        auto& v0 = voices[0];
        const bool legatoNoRetrig = (vMode == VoiceMode::legato) && hadHeld && v0.active;
        const bool shouldGlide = ((gMode == GlideMode::always) && hasLastNote) || (hadHeld && v0.active);
        const double glideFrom = v0.active ? v0.currentPitch : static_cast<double>(lastMidiNote);
        triggerVoice(0, note, velocity, ch, legatoNoRetrig, shouldGlide, glideFrom);
        return 0;
    }

    bool resumeMono(VoiceMode vMode) noexcept HBA_NONBLOCKING {
        const auto top = monoStack.top();
        if (top.note < 0)
            return false;
        auto& v = voices[0];
        v.midiNote = v.sourceNote = top.note;
        v.memberChannel = top.channel;
        v.targetPitch = static_cast<double>(top.note);
        v.held = true;
        v.sustained = false;
        v.velocity = top.velocity;
        v.notePressure = top.pressure;
        if (vMode == VoiceMode::mono) {
            v.ageSeconds = 0.;
            v.ampEnv.trigger();
            v.fltEnv.trigger();
            v.modEnv.trigger();
        }
        return true;
    }

    void noteOff(int midiNote, int memberChannel, VoiceMode vMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = memberChannel;
        if (vMode != VoiceMode::poly) {
            auto& v = voices[0];
            if (!monoStack.release(note, ch) || note != v.midiNote || ch != v.memberChannel)
                return;
            if (resumeMono(vMode))
                return;
            if (pedals.holds(ch) && !pattern.enabled()) {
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
                if (pedals.holds(ch) && !pattern.enabled()) {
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

    void pressKey(int note, float velocity, int member) noexcept HBA_NONBLOCKING {
        pattern.press(note, velocity, member);
        if (!pattern.enabled())
            noteOn(note, velocity, member, lastVoiceMode, lastGlideMode);
    }

    void releaseKey(int note, int member) noexcept HBA_NONBLOCKING {
        pattern.release(note, member, pedals.holds(member));
        if (!pattern.enabled())
            noteOff(note, member, lastVoiceMode);
    }

    auto patternOn() noexcept HBA_NONBLOCKING {
        return [this](int note, float velocity, int member, float pressure, int source) noexcept HBA_NONBLOCKING {
            const int idx = noteOn(note, velocity, member, lastVoiceMode, lastGlideMode);
            auto& v = voices[static_cast<std::size_t>(idx)];
            v.sourceNote = source;
            v.notePressure = pressure;
            if (lastVoiceMode != VoiceMode::poly && pressure > 0.f)
                monoStack.setPressure(note, pressure, member);
        };
    }

    void syncTouchPlay(VoiceMode vMode) noexcept HBA_NONBLOCKING {
        const std::uint64_t packed = touchPacked.load(std::memory_order_acquire);
        const bool touchActive = (packed & 1u) != 0u;
        const int touchChordMode = static_cast<int>((packed >> 1) & 3u);
        const int touchMidiNote = static_cast<int>((packed >> 3) & 0x7fu);

        auto releaseTouch = [&]() noexcept {
            for (int i = 0; i < touchNoteCount; ++i) {
                if (touchNotes[static_cast<std::size_t>(i)] >= 0)
                    releaseKey(touchNotes[static_cast<std::size_t>(i)], kAudition);
            }
            touchNoteCount = 0;
            for (auto& x : touchNotes)
                x = -1;
        };

        if (touchActive &&
            (!touchWasActive || touchChordMode != lastTouchChordMode || touchMidiNote != lastTouchPitch)) {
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
                pressKey(n, 0.80f, kAudition);
                if (vMode != VoiceMode::poly && !pattern.enabled())
                    break;
            }
            touchWasActive = true;
            lastTouchChordMode = touchChordMode;
            lastTouchPitch = touchMidiNote;
        } else if (!touchActive && touchWasActive) {
            releaseTouch();
            touchWasActive = false;
            lastTouchChordMode = -1;
        }
    }

    void allNotesOff(bool keepAudition, int member = 0) noexcept HBA_NONBLOCKING {
        if (keepAudition)
            monoStack.clearMidi(member);
        else
            monoStack.clear();
        bool stillHeld = false;
        for (auto& v : voices) {
            if (keepAudition && v.active) {
                if (v.memberChannel == kAudition || (member > 0 && v.memberChannel != member)) {
                    stillHeld |= v.held || v.sustained;
                    continue;
                }
                if (lastVoiceMode != VoiceMode::poly && &v == &voices[0] && resumeMono(lastVoiceMode)) {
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

    void setSustain(bool down, int member = 0) noexcept HBA_NONBLOCKING {
        // Sustain pedal release handling
        if (pedals.set(down, member)) {
            pattern.pedalUp(pedals);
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

    void setVoicing(VoiceMode mode, GlideMode glide) noexcept HBA_NONBLOCKING {
        if ((mode == VoiceMode::poly) != (lastVoiceMode == VoiceMode::poly)) {
            // Old notes can no longer be matched by the other allocator's release path.
            allNotesOff(false);
            if (pattern.enabled()) {
                pattern.restart();
            } else {
                pattern.reset();
                touchWasActive = false;
                touchNoteCount = 0;
            }
        }
        lastVoiceMode = mode;
        lastGlideMode = glide;
    }

    void prepareInput(const Params& params, const Transport& transport) noexcept HBA_NONBLOCKING {
        const bool wasOn = pattern.enabled();
        if (wasOn && hostPlaying && !transport.playing) {
            pattern.clearMidi(0);
            allNotesOff(true);
        }
        const auto mode = static_cast<VoiceMode>(params.choice(ParamId::voiceMode));
        const auto glide = static_cast<GlideMode>(params.choice(ParamId::glideMode));
        pattern.configure(static_cast<PatternMode>(params.choice(ParamId::patternMode)));
        if (wasOn != pattern.enabled()) {
            // Change both allocators together so a preset switch releases the old
            // voices only once and keeps the fingers that will play the new ones.
            allNotesOff(false);
            lastVoiceMode = mode;
            lastGlideMode = glide;
            for (int i = 0; i < touchNoteCount; ++i)
                pattern.release(touchNotes[static_cast<std::size_t>(i)], kAudition, false);
            touchWasActive = false;
            touchNoteCount = 0;
            if (!pattern.enabled())
                pattern.resumeHeld(patternOn());
        } else {
            setVoicing(mode, glide);
        }
        if (transport.playing) {
            const double ahead = transport.ppq - patternPpq;
            if (!hostPlaying || jumped(ahead)) {
                pattern.restart();
                patternPpq = transport.ppq;
            } else if (std::abs(ahead) > transport.bpm / (60. * sampleRate)) {
                pattern.follow(ahead / kPatternQuarters[static_cast<std::size_t>(params.choice(ParamId::patternRate))]);
                patternPpq = transport.ppq;
            }
        }
        hostPlaying = transport.playing;
    }

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples, OutputSlice slice) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (numSamples <= 0 || outL == nullptr || outR == nullptr)
            return;

        setSustain(expression.sustain);

        prepareInput(params, transport);
        syncTouchPlay(lastVoiceMode);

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
            subLift.reset();
            // Flush active Comb buffers when oversampling rate changes so stale delay samples do not pitch-jump.
            for (auto& v : voices) {
                for (auto& ch : v.channels)
                    ch.reset();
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

        // Space left mid-tail would replay it when the audition ends.
        const bool dry = dryAudition.load(std::memory_order_relaxed);
        if (dry != playingDry) {
            ensemble.reset();
            phaser.reset();
            echo.reset();
            playingDry = dry;
        }

        const double osSr = sampleRate * static_cast<double>(os);
        const double bpm =
            (transport.bpm >= 20.0 && transport.bpm <= 400.0 && std::isfinite(transport.bpm)) ? transport.bpm : 120.0;
        lastBpm.store(bpm, std::memory_order_relaxed);
        const double beatsPerSample = bpm / (60.0 * sampleRate);
        const double barQuarters = std::clamp(transport.barQuarters, 0.0625, 256.0);
        const double barSamples = barQuarters / beatsPerSample;
        const bool seek = transport.playing && jumped(transport.ppq - internalPpq);
        if (transport.playing) {
            internalPpq = transport.ppq;
            internalBarStart = transport.barStart;
        }
        const double firstBar = (internalPpq - internalBarStart) / barQuarters;
        const auto seqMode = static_cast<SequenceMode>(params.choice(ParamId::seqMode));
        const int seqLength = params.choice(ParamId::seqLength);
        const double beats = sequenceBeats(seqLength);
        double phaseBase = 0.;
        const auto phaseAt = [&](const Params& played) noexcept HBA_NONBLOCKING {
            const double phase = phaseBase + played[ParamId::seqPhase];
            return seqMode == SequenceMode::once ? std::clamp(phase, 0., 1.) : hba::dsp::frac(phase);
        };
        const bool receiving = slice.scL != nullptr;
        if (captureLength != seqLength || telemetry.sidechain != receiving) {
            pending.clear();
            telemetry.capture.clear();
        }
        if ((telemetry.sidechain && !receiving) || capturePlaying != transport.playing || seek) {
            listener.reset();
            pending.clear();
        }
        capturePlaying = transport.playing;
        captureLength = seqLength;
        telemetry.sidechain = receiving;
        // At low sample rates a fast phrase may fit fewer than 32 samples in each frame.
        const auto frameSamples =
            static_cast<int>(beats / (beatsPerSample * static_cast<double>(pending.frames.size())));
        const int controlSamples = receiving ? std::clamp(frameSamples, 1, kControlBlock) : kControlBlock;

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

        auto totals = slice.offset == 0 ? BlockMeters{} : meters;

        const auto f1Model = filt1ModelAt(params.choice(ParamId::filt1Model));
        const auto f2Model = filt2ModelAt(params.choice(ParamId::filt2Model));
        const auto filtRouting = static_cast<FilterRouting>(params.choice(ParamId::filtRouting));
        const auto driveMode = static_cast<DriveMode>(params.choice(ParamId::driveMode));
        const bool gainComp = params.on(ParamId::filtGainComp);
        const bool echoSync = params.on(ParamId::echoSync);
        const int echoDiv = params.choice(ParamId::echoDiv);
        const bool limitOn = params.on(ParamId::limit) && !dry;
        const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));
        const double bendRangeSt =
            static_cast<double>(kBendSemitones[static_cast<std::size_t>(params.choice(ParamId::bendRange))]);
        const double octShiftSt = 12.0 * std::round(static_cast<double>(params[ParamId::octave]));

        ModConfigs lastLiveMods{};
        ModSums lastSums{};
        ModSends lastSends{};
        const Voice* lead = nullptr;
        const double gainAlpha = 1.0 - std::exp(-1.0 / (0.005 * sampleRate));
        const double paramAlpha = 1.0 - std::exp(-1.0 / (0.0015 * sampleRate));
        const double dcCoeff = 1.0 - (kTwoPi * 12.0 / sampleRate);

        struct VoiceChunkParams {
            double f1CutoffBase = 3800.0;
            double logF1Cut = 11.89;
            double f1Res = 0.24;
            double f1Shape = 0.35;
            double f1EnvAmt = 0.32;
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
            double velToAmp = 0.;
            double vibrato = 0.;
            double glideCoef = 1.;
            AdsrCoefs ampCoefs{}, fltCoefs{}, modCoefs{};
        };

        auto fillVoiceChunk = [&](const Params& played) noexcept HBA_NONBLOCKING -> VoiceChunkParams {
            auto vm = [&](ParamId id) noexcept HBA_NONBLOCKING -> double { return played[id]; };
            VoiceChunkParams vp{};
            vp.vibrato = vm(ParamId::vibrato);
            vp.f1CutoffBase = std::clamp(vm(ParamId::filt1Cutoff), 20.0, 20000.0);
            vp.logF1Cut = std::log2(vp.f1CutoffBase);
            vp.f1Res = std::clamp(vm(ParamId::filt1Res), 0.0, 1.0);
            vp.f1Shape = std::clamp(vm(ParamId::filt1Shape), 0.0, 1.0);
            vp.f1EnvAmt = std::clamp(vm(ParamId::filt1EnvAmt), -1.0, 1.0);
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
            vp.ampCoefs = makeAdsrCoefs(sampleRate, vm(ParamId::ampAttack), vm(ParamId::ampDecay),
                                        vm(ParamId::ampSustain), vm(ParamId::ampRelease));
            vp.fltCoefs = makeAdsrCoefs(sampleRate, vm(ParamId::fltAttack), vm(ParamId::fltDecay),
                                        vm(ParamId::fltSustain), vm(ParamId::fltRelease));
            vp.modCoefs = makeAdsrCoefs(sampleRate, vm(ParamId::modAttack), vm(ParamId::modDecay),
                                        vm(ParamId::modSustain), vm(ParamId::modRelease));
            vp.velToAmp = std::clamp(vm(ParamId::velToAmp), 0.0, 1.0);
            const double glideMs = std::max(0.0, vm(ParamId::glideMs));
            // Reaches 90% of target interval in glideMs (matches UI glideGraph 1 - exp(-2.302585 * t / time)).
            vp.glideCoef =
                (glideMs < 0.25) ? 1.0 : (1.0 - std::exp(-2.3025850929940459 / (glideMs * 0.001 * sampleRate)));

            return vp;
        };

        auto latestVoice = [&]() noexcept HBA_NONBLOCKING {
            const Voice* latest = nullptr;
            for (const auto& v : voices)
                if (v.active && (!latest || v.age > latest->age))
                    latest = &v;
            return latest;
        };
        auto voiceSources = [&](ModSourceValues& values, const Voice& v) noexcept HBA_NONBLOCKING {
            const auto ch = static_cast<std::size_t>(v.memberChannel);
            values[static_cast<std::size_t>(ModSource::fltEnv)] = v.fltEnv.level();
            values[static_cast<std::size_t>(ModSource::modEnv)] = v.modEnv.level();
            values[static_cast<std::size_t>(ModSource::key)] = std::clamp((v.currentPitch - 60.) / 48., -1., 1.);
            values[static_cast<std::size_t>(ModSource::vel)] = v.velocity;
            values[static_cast<std::size_t>(ModSource::voiceRnd)] = v.voiceRnd;
            const float pressure = ch > 1 ? chPress[ch] : 0.f;
            values[static_cast<std::size_t>(ModSource::pressure)] =
                std::max(expression.pressure, std::max(pressure, v.notePressure));
            values[static_cast<std::size_t>(ModSource::slide)] =
                ch > 1 ? std::clamp(expression.slide + chSlide[ch], -1.f, 1.f) : expression.slide;
            values[static_cast<std::size_t>(ModSource::bend)] =
                ch > 1 ? std::clamp(static_cast<double>(expression.pitchBend) +
                                        static_cast<double>(chBendSt[ch]) /
                                            std::max(1., static_cast<double>(memberBendRangeSt)),
                                    -1., 1.)
                       : static_cast<double>(expression.pitchBend);
        };

        const double masterBendSt = expression.hasMasterBendSt
                                        ? static_cast<double>(expression.masterBendSt)
                                        : static_cast<double>(expression.pitchBend) * bendRangeSt;
        const auto pitch = [&](const Voice& v, double vibrato) noexcept HBA_NONBLOCKING {
            const double member = v.memberChannel > 1 ? chBendSt[static_cast<std::size_t>(v.memberChannel)] : 0.;
            const double depth = vibrato * std::clamp((v.ageSeconds - .055) / .2, 0., 1.);
            const double drift =
                depth > 0. ? .55 * depth * std::sin(kTwoPi * (5.15 + .38 * v.voiceRnd) * v.ageSeconds) : 0.;
            return hba::dsp::midiToHz(v.currentPitch + octShiftSt + masterBendSt + member + drift);
        };
        const double patternSamples =
            kPatternQuarters[static_cast<std::size_t>(params.choice(ParamId::patternRate))] / beatsPerSample;
        int pos = 0;
        while (pos < numSamples) {
            int chunk = std::min(controlSamples, numSamples - pos);
            if (pattern.enabled())
                chunk = pattern.advance(
                    params, chunk, patternSamples,
                    [&](int note, int member) noexcept HBA_NONBLOCKING { noteOff(note, member, lastVoiceMode); },
                    patternOn());
            // Refresh lead-voice sources every 32-sample control chunk and clear envelopes when idle.
            lead = latestVoice();
            if (lead) {
                voiceSources(modSources, *lead);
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
            phaseBase = (seqMode == SequenceMode::sync ? laneClock.hostPpq : laneClock.notePpq) / beats;
            lastLiveMods = hba::core::runModulators<MotionTraits>(params, routes, modCurves, laneClock, modSources,
                                                                  motionScale, &modPlayback);
            lastSums = Matrix::sums(routes, modSources, lastSends);

            if (receiving) {
                // Read the entire slice of aliased input before rendering over it.
                const auto* right = slice.scR ? slice.scR : slice.scL;
                for (int n = pos; n < pos + chunk; ++n)
                    listener.push(.5f * (slice.scL[n] + right[n]), sampleRate);
                telemetry.live = listener.read();
                // Publish complete phrases only. A rest or a stop between syllables
                // must not erase the previous take while the player reaches for Capture.
                const auto phase = hba::dsp::frac(laneClock.hostPpq / beats);
                const int frame = static_cast<int>(phase * static_cast<double>(pending.frames.size()));
                if (pending.ready() && pending.previous != frame)
                    pending.clear();
                pending.record(phase, telemetry.live);
                if (pending.ready() && pending.audible())
                    telemetry.capture = pending;
            } else {
                telemetry.live = {.5f, .5f, 0.f, 0.f};
            }

            const auto leadParams = Matrix::apply(params, lastSums);
            const auto mv = [&](ParamId id) noexcept HBA_NONBLOCKING -> double { return leadParams[id]; };
            const VoiceChunkParams leadChunk = fillVoiceChunk(leadParams);
            std::array<VoiceChunkParams, kMaxVoices> voiceChunk{};
            for (std::size_t vi = 0; vi < voices.size(); ++vi) {
                auto& v = voices[vi];
                if (!v.active)
                    continue;
                auto update = [&](const Params& played, const VoiceChunkParams& controls) noexcept HBA_NONBLOCKING {
                    const auto art = articulate(played, sequence, phaseAt(played), telemetry.live);
                    voiceChunk[vi] = controls;
                    if (controls.glideCoef == 1.)
                        v.currentPitch = v.targetPitch;
                    v.oscillator.update(played, art, pitch(v, controls.vibrato), sampleRate, chunk, v.ageSeconds);
                };
                if (!hasVoiceRoutes || &v == lead) {
                    update(leadParams, leadChunk);
                } else {
                    ModSourceValues vs = modSources;
                    voiceSources(vs, v);
                    const auto played = Matrix::apply(params, Matrix::sums(routes, vs));
                    update(played, fillVoiceChunk(played));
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
            const double echoSec = echoSync ? (kEchoDivQuarters[static_cast<std::size_t>(echoDiv)] * (60.0 / bpm))
                                            : (std::clamp(mv(ParamId::echoTime), 40.0, 1200.0) * 0.001);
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
                telemetry.effectiveF1Hz = static_cast<float>(leadChunk.f1CutoffBase);
                telemetry.effectiveF2Hz = static_cast<float>(leadChunk.f2CutoffBase);
            }

            // Process chunk samples
            for (int n = 0; n < chunk; ++n) {
                std::array<float, 4> osBufL{}, osBufR{};
                double subMix = 0.;
                const double voiceTrim = (lastVoiceMode == VoiceMode::poly) ? .77 : .96;
                for (int vi = 0; vi < kMaxVoices; ++vi) {
                    auto& v = voices[static_cast<std::size_t>(vi)];
                    if (!v.active)
                        continue;

                    const auto& vp = voiceChunk[static_cast<std::size_t>(vi)];
                    const double ae = v.ampEnv.tick(vp.ampCoefs.rates, vp.ampCoefs.sus);
                    const double fe = v.fltEnv.tick(vp.fltCoefs.rates, vp.fltCoefs.sus);
                    const double me = v.modEnv.tick(vp.modCoefs.rates, vp.modCoefs.sus);
                    if (!v.ampEnv.active()) {
                        v.active = false;
                        continue;
                    }
                    v.currentPitch += (v.targetPitch - v.currentPitch) * vp.glideCoef;

                    v.fundamental = pitch(v, vp.vibrato);
                    v.ageSeconds += 1. / sampleRate;

                    const double velAmpGain = (1.0 - vp.velToAmp) + vp.velToAmp * static_cast<double>(v.velocity);
                    if (!v.sm.init) {
                        v.sm.logF1Cut = vp.logF1Cut;
                        v.sm.f1Res = vp.f1Res;
                        v.sm.f1Shape = vp.f1Shape;
                        v.sm.f1EnvAmt = vp.f1EnvAmt;
                        v.sm.driveAmt = vp.driveAmt;
                        v.sm.logF2Cut = vp.logF2Cut;
                        v.sm.f2Res = vp.f2Res;
                        v.sm.f2Shape = vp.f2Shape;
                        v.sm.f2EnvAmt = vp.f2EnvAmt;
                        v.sm.filtBalance = vp.filtBalance;
                        v.sm.subLevel = vp.subLevel;
                        v.sm.init = true;
                    } else {
                        v.sm.logF1Cut += paramAlpha * (vp.logF1Cut - v.sm.logF1Cut);
                        v.sm.f1Res += paramAlpha * (vp.f1Res - v.sm.f1Res);
                        v.sm.f1Shape += paramAlpha * (vp.f1Shape - v.sm.f1Shape);
                        v.sm.f1EnvAmt += paramAlpha * (vp.f1EnvAmt - v.sm.f1EnvAmt);
                        v.sm.driveAmt += paramAlpha * (vp.driveAmt - v.sm.driveAmt);
                        v.sm.logF2Cut += paramAlpha * (vp.logF2Cut - v.sm.logF2Cut);
                        v.sm.f2Res += paramAlpha * (vp.f2Res - v.sm.f2Res);
                        v.sm.f2Shape += paramAlpha * (vp.f2Shape - v.sm.f2Shape);
                        v.sm.f2EnvAmt += paramAlpha * (vp.f2EnvAmt - v.sm.f2EnvAmt);
                        v.sm.filtBalance += paramAlpha * (vp.filtBalance - v.sm.filtBalance);
                        v.sm.subLevel += paramAlpha * (vp.subLevel - v.sm.subLevel);
                    }

                    const double keyOct = (v.currentPitch - 60.0) / 12.0;
                    const double velOct = vp.velToFilt * (static_cast<double>(v.velocity) - 0.5) * 3.0;
                    const auto& sm = v.sm;
                    const double f1Hz =
                        std::clamp(std::exp2(sm.logF1Cut + vp.f1KeyTrack * keyOct + sm.f1EnvAmt * 5.2 * fe + velOct),
                                   20.0, 0.44 * osSr);
                    const double f2Hz = std::clamp(
                        std::exp2(sm.logF2Cut + vp.f2KeyTrack * keyOct + sm.f2EnvAmt * 5.2 * fe + 0.6 * velOct), 20.0,
                        0.44 * osSr);
                    v.effectiveF1Hz = f1Hz;
                    v.effectiveF2Hz = f2Hz;
                    const FilterSpec sp1{f1Model, f1Hz, sm.f1Res, sm.f1Shape, gainComp};
                    const FilterSpec sp2{f2Model, f2Hz, sm.f2Res, sm.f2Shape, gainComp};
                    totals.peakAmpEnv = std::max(totals.peakAmpEnv, ae);
                    totals.peakFltEnv = std::max(totals.peakFltEnv, fe);
                    totals.peakModEnv = std::max(totals.peakModEnv, me);
                    const double gain = ae * velAmpGain * voiceTrim;
                    double left{}, right{}, sub{};
                    v.oscillator.tick(v.fundamental, sampleRate, left, right, sub);
                    subMix += sub * sm.subLevel * .62 * gain;
                    std::array<float, 4> voicedL, voicedR, noiseL, noiseR;
                    v.channels[0].up(os, left - v.oscillator.noiseLeft(), voicedL);
                    v.channels[1].up(os, right - v.oscillator.noiseRight(), voicedR);
                    v.channels[2].up(os, v.oscillator.noiseLeft(), noiseL);
                    v.channels[3].up(os, v.oscillator.noiseRight(), noiseR);
                    for (int i = 0; i < os; ++i) {
                        const auto k = static_cast<std::size_t>(i);
                        const double l = v.filterL.process(sp1, sp2, filtRouting, sm.filtBalance, driveMode,
                                                           sm.driveAmt, osSr, voicedL[k], noiseL[k]);
                        const double r = v.filterR.process(sp1, sp2, filtRouting, sm.filtBalance, driveMode,
                                                           sm.driveAmt, osSr, voicedR[k], noiseR[k]);
                        if (!std::isfinite(l) || !std::isfinite(r)) {
                            v.filterL.reset();
                            v.filterR.reset();
                            continue;
                        }
                        osBufL[k] += static_cast<float>(l * gain);
                        osBufR[k] += static_cast<float>(r * gain);
                    }
                }
                std::array<float, 4> subSamples;
                subLift.up(os, subMix, subSamples);
                for (int i = 0; i < os; ++i) {
                    const auto k = static_cast<std::size_t>(i);
                    osBufL[k] += subSamples[k];
                    osBufR[k] += subSamples[k];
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

                // Gentle 12 Hz DC blocker to remove asymmetric shaper DC bias before Space FX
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
                if (!dry) {
                    ensemble.process(sampleRate, smoothChorusMix, chorusDepth, chorusRate, sampleL, sampleR);
                    phaser.process(sampleRate, smoothPhaserMix, phaserRate, phaserFb, sampleL, sampleR);
                    echo.process(sampleRate, smoothEchoMix, echoSec, echoFb, echoDiff, echoDamp, sampleL, sampleR);
                }

                // Sample-rate-invariant smooth output gain trim (~5 ms)
                smoothOutGain += gainAlpha * (targetOutGain - smoothOutGain);
                sampleL *= smoothOutGain;
                sampleR *= smoothOutGain;

                // Soft protective linked peak limiter
                if (slice.bypassed) {
                    sampleL = sampleR = 0.;
                } else if (limitOn) {
                    const double gr = hba::dsp::softClipLinked(sampleL, sampleR, 0.82 * ceilingLin, ceilingLin);
                    totals.worstGr = std::min(totals.worstGr, gr);
                }

                if (!std::isfinite(sampleL))
                    sampleL = 0.0;
                if (!std::isfinite(sampleR))
                    sampleR = 0.0;

                outL[pos + n] = static_cast<float>(sampleL);
                outR[pos + n] = static_cast<float>(sampleR);
                const float fL = slice.mono ? .5f * (outL[pos + n] + outR[pos + n]) : outL[pos + n];
                const float fR = slice.mono ? fL : outR[pos + n];

                totals.peakL = std::max(totals.peakL, std::abs(fL));
                totals.peakR = std::max(totals.peakR, std::abs(fR));
                totals.sumSqL += static_cast<double>(fL) * fL;
                totals.sumSqR += static_cast<double>(fR) * fR;
                totals.sumProdLR += static_cast<double>(fL) * fR;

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
            patternPpq += beatsPerSample * static_cast<double>(chunk);
            laneClock.noteSec += dtSec;
            laneClock.notePpq += beatsPerSample * static_cast<double>(chunk);

            pos += chunk;
        }

        // Update TelemetrySnapshot (lock-free, no allocation)
        meters = totals;
        telemetry.peakL = totals.peakL;
        telemetry.peakR = totals.peakR;
        telemetry.limiterGrDb = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, totals.worstGr)));
        const double denomCorr = std::sqrt(totals.sumSqL * totals.sumSqR);
        telemetry.stereoCorr =
            (denomCorr > 1.0e-10) ? static_cast<float>(std::clamp(totals.sumProdLR / denomCorr, -1.0, 1.0)) : 1.0f;

        telemetry.ampEnvPeak = static_cast<float>(totals.peakAmpEnv);
        telemetry.fltEnvPeak = static_cast<float>(totals.peakFltEnv);
        telemetry.modEnvPeak = static_cast<float>(totals.peakModEnv);

        int activeCount = 0;
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto& v = voices[static_cast<std::size_t>(i)];
            auto& tv = telemetry.voices[static_cast<std::size_t>(i)];
            tv.active = v.active;
            tv.midiNote = v.midiNote;
            tv.ampEnv = static_cast<float>(v.ampEnv.level());
            tv.fltEnv = static_cast<float>(v.fltEnv.level());
            if (v.active)
                ++activeCount;
        }
        telemetry.patternStep = pattern.step();
        telemetry.activeVoices = activeCount;
        telemetry.active = (activeCount > 0) || (totals.peakL > 1.0e-4f) || (totals.peakR > 1.0e-4f);
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.oversampling = activeOs;
        telemetry.spectrum = spectrum.smoothed;
        // Linearize stereo Lissajous waveform oldest -> newest so the scope never draws a wrap-around chord.
        for (int i = 0; i < kTelemetryWavePts; ++i) {
            const auto srcIdx = static_cast<std::size_t>((waveWrite + i) & (kTelemetryWavePts - 1));
            telemetry.outWaveL[static_cast<std::size_t>(i)] = waveRingL[srcIdx];
            telemetry.outWaveR[static_cast<std::size_t>(i)] = waveRingR[srcIdx];
        }
        // A release can finish inside the final control chunk. The display's
        // sources and clocks must then belong to the voice behind its partials.
        const Voice* newest = latestVoice();
        if (newest && newest != lead) {
            voiceSources(modSources, *newest);
            lastSums = Matrix::sums(routes, modSources, lastSends);
        }
        telemetry.modulated = Matrix::apply(params, lastSums);
        const auto phase = phaseAt(telemetry.modulated);
        telemetry.seqPhase = static_cast<float>(phase);
        telemetry.played = articulate(telemetry.modulated, sequence, phase, telemetry.live);

        // Populate Motion modulator telemetry for the UI curves and live playheads
        telemetry.modSends = lastSends;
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

        const auto barPhase = hba::dsp::frac(firstBar + static_cast<double>(numSamples) / barSamples);
        telemetry.barPhase = static_cast<float>(barPhase);
        telemetry.ageSeconds = newest ? newest->ageSeconds : 0.;
        telemetry.fundamentalHz = newest ? newest->fundamental : 0.;
        if (newest) {
            telemetry.effectiveF1Hz = static_cast<float>(newest->effectiveF1Hz);
            telemetry.effectiveF2Hz = static_cast<float>(newest->effectiveF2Hz);
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int) { impl_->prepare(sampleRate); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }

void Engine::setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING {
    impl_->osOverride.store(factor, std::memory_order_relaxed);
}

void Engine::setDryAudition(bool dry) noexcept HBA_NONBLOCKING {
    impl_->dryAudition.store(dry, std::memory_order_relaxed);
}

int Engine::latencyForOversampling(int factor) noexcept HBA_NONBLOCKING {
    if (factor >= 4)
        return 5;
    if (factor >= 2)
        return 4;
    return 0;
}

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setFseq(const Fseq& fseq) noexcept HBA_NONBLOCKING { impl_->sequence = fseq; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept HBA_NONBLOCKING {
    impl_->setVoicing(voiceMode, glideMode);
}

void Engine::prepareInput(const Params& params, const Transport& transport) noexcept HBA_NONBLOCKING {
    impl_->prepareInput(params, transport);
}

void Engine::noteOn(int midiNote, float velocity, int memberChannel) noexcept HBA_NONBLOCKING {
    impl_->pressKey(std::clamp(midiNote, 0, 127), velocity, std::clamp(memberChannel, 1, 16));
}

void Engine::noteOff(int midiNote, int memberChannel, float releaseVelocity) noexcept HBA_NONBLOCKING {
    if (memberChannel >= 2) {
        for (auto& v : impl_->voices)
            if (v.held && v.sourceNote == midiNote && v.memberChannel == memberChannel)
                v.ampEnv.setReleaseVelocity(releaseVelocity);
    }
    impl_->releaseKey(std::clamp(midiNote, 0, 127), std::clamp(memberChannel, 1, 16));
}

void Engine::allNotesOff(int member) noexcept HBA_NONBLOCKING {
    impl_->pattern.clearMidi(member);
    impl_->allNotesOff(true, member);
}

void Engine::setSustain(bool down, int member) noexcept HBA_NONBLOCKING { impl_->setSustain(down, member); }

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
    const int note = std::clamp(midiNote, 0, 127);
    const float p = std::clamp(norm01, 0.0f, 1.0f);
    impl_->pattern.pressure(note, p, member);
    impl_->monoStack.setPressure(note, p, member);
    for (auto& v : impl_->voices) {
        if (v.active && v.memberChannel != kAudition && v.sourceNote == note &&
            (member == 0 || v.memberChannel == member))
            v.notePressure = p;
    }
}

void Engine::clearNotePressures(int member) noexcept HBA_NONBLOCKING {
    impl_->pattern.pressure(-1, 0.f, member);
    impl_->monoStack.clearPressures(member);
    for (auto& v : impl_->voices)
        if (member == 0 || v.memberChannel == member)
            v.notePressure = 0.0f;
}

void Engine::clearMemberExpression() noexcept HBA_NONBLOCKING {
    impl_->clearMemberControllers();
    clearNotePressures();
}

void Engine::setTouchPlayState(bool active, int midiNote, int chordMode) noexcept HBA_NONBLOCKING {
    impl_->touchPacked.store(Impl::packTouch(active, midiNote, chordMode), std::memory_order_release);
}

void Engine::process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                     float* outR, int numSamples, OutputSlice slice) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, expression, outL, outR, numSamples, slice);
}

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING {
    const auto extreme = [&](ParamId id, bool highest) noexcept HBA_NONBLOCKING {
        ModSums sums{};
        if (const auto dest = Matrix::destFor(id)) {
            const auto [low, high] = Matrix::bounds(routes, *dest);
            sums[static_cast<std::size_t>(*dest)] = highest ? high : low;
        }
        return Matrix::moved(params, sums, id);
    };
    const auto maximum = [&](ParamId id) noexcept HBA_NONBLOCKING { return extreme(id, true); };
    // The release control times a 60 dB drop. A voice is freed at -80 dB.
    const double release = maximum(ParamId::ampRelease) * 0.001 * (4.0 / 3.0);
    double tail = release + 0.05;
    if (maximum(ParamId::echoMix) > 0.0) {
        // The echo takes the most feedback where Diffusion is lowest and Damp highest.
        const double fb =
            HadamardCrystalEcho::decayingFeedback(std::clamp(maximum(ParamId::echoFeedback), 0.0, 0.90),
                                                  extreme(ParamId::echoDiffusion, false), maximum(ParamId::echoDamp));
        const double bpm = impl_->lastBpm.load(std::memory_order_relaxed);
        const int echoDiv = params.choice(ParamId::echoDiv);
        const double delaySec = params.on(ParamId::echoSync)
                                    ? (kEchoDivQuarters[static_cast<std::size_t>(echoDiv)] * (60.0 / bpm))
                                    : (maximum(ParamId::echoTime) * 0.001);
        // First tap has unity gain. Allow subsequent taps down to -60 dB.
        const double repeats = fb > 0. ? 1. + std::ceil(-3.0 / std::log10(fb)) : 1.;
        tail += delaySec * repeats;
    }
    return tail;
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

} // namespace tf
