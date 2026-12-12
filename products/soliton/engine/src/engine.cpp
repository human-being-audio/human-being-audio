// SPDX-License-Identifier: AGPL-3.0-or-later
// Soliton additive polysynth.
#include "so/engine.h"

#include "so/echo.h"
#include "so/preset.h"
#include "oscillator.h"

#include <hba/core/motion.h>
#include <hba/dsp/adsr.h>
#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/ensemble_space.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/log_spectrum.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/voice_allocator.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>

namespace so {

using hba::dsp::HadamardCrystalEcho;
using hba::dsp::SymphonicEnsemble;

namespace {

inline constexpr int kAudition = hba::dsp::MemberNotes::kAudition;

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

struct Voice {
    bool active = false;
    bool held = false;
    bool sustained = false;
    int midiNote = 60;
    int memberChannel = 1;
    std::uint64_t age = 0;
    float velocity = 0.8f;
    float voiceRnd = 0.0f;     // deterministic per-voice bipolar offset in [-1, 1]
    float notePressure = 0.0f; // per-note polyphonic aftertouch in [0, 1]

    double targetPitch = 60.0;
    double currentPitch = 60.0;

    PartialBank bank;
    VoiceBlock audio;
    int ready = 0;
    std::size_t read = 0;
    AdsrCoefs amp, flt, mod;
    double velocitySensitivity = 1.;
    double scan = 0., phaser = 0., orbit = 0.;
    hba::dsp::Smoother velocityGain;
    hba::dsp::Adsr ampEnv{kEnvShape};
    hba::dsp::Adsr fltEnv{kEnvShape};
    hba::dsp::Adsr modEnv{kEnvShape};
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
        ampEnv.reset();
        fltEnv.reset();
        modEnv.reset();
    }
};

} // namespace

struct Engine::Impl {
    const spectral::Lattice lattice;
    const SpectralImage* image = nullptr;
    double sampleRate = 48000.0;
    std::atomic<double> lastBpm{120.0};
    std::atomic<int> osOverride{0};
    int activeOs = 2;

    std::array<Voice, kMaxVoices> voices{};
    hba::dsp::MemberNotes monoStack{};
    std::uint64_t noteCounter = 0;
    int lastMidiNote = 60;
    bool hasLastNote = false;
    bool sustainDown = false;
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
    double internalPpq = 0.0;
    double freeClockSec = 0.0;
    double motionScale = 1.0;
    int untilControl = kControlBlock;
    bool newNote = false;
    ModConfigs lastLiveMods{};
    ModSums lastSums{};
    ModSends lastSends{};

    // Oversampling decimators (pre-initialized in prepare() for 2x and 4x)
    hba::dsp::Decimator decim2L, decim2R;
    hba::dsp::Decimator decim4L, decim4R;

    // Output Space chain
    hba::dsp::Decimator decim2Sub, decim4Sub;
    SymphonicEnsemble ensemble;
    HadamardCrystalEcho echo;

    double smoothOutGain = 1.0;
    double smoothChorusMix = 0.0;
    double smoothEchoMix = 0.0;
    bool spaceSmoothInit = false;

    // Live telemetry buffers
    hba::dsp::LogSpectrum<kTelemetrySpecBins> spectrum;
    TelemetrySnapshot telemetry{};
    struct BlockMeters {
        double peakAmpEnv = 0., peakFltEnv = 0., peakModEnv = 0.;
        float peakL = 0.f, peakR = 0.f;
        double worstGr = 1.;
    } meters;
    void prepare(double sr) {
        sampleRate = std::clamp(std::isfinite(sr) ? sr : 48000.0, 8000.0, 768000.0);
        decim2Sub.prepare(2);
        decim4Sub.prepare(4);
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
        sustainDown = false;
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
        lastBpm.store(120., std::memory_order_relaxed);
        untilControl = kControlBlock;
        newNote = false;
        internalPpq = 0.0;
        freeClockSec = 0.0;
        decim2L.reset();
        decim2R.reset();
        decim4L.reset();
        decim4R.reset();
        ensemble.reset();
        decim2Sub.reset();
        decim4Sub.reset();
        echo.reset();
        smoothChorusMix = 0.0;
        smoothEchoMix = 0.0;
        spaceSmoothInit = false;
        spectrum.reset();
        telemetry = {};
        meters = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
    }

    void clearMemberControllers() noexcept HBA_NONBLOCKING {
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
        v.midiNote = midiNote;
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
                v.bank.start(lattice, static_cast<std::uint32_t>(v.age) * 0x9e3779b9u);
                v.scan = v.phaser = v.orbit = 0.;
                v.velocityGain.reset();
                v.ready = 0;
            }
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
        newNote = true;
    }

    void noteOn(int midiNote, float velocity, int memberChannel, VoiceMode vMode,
                GlideMode gMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = memberChannel;
        if (vMode == VoiceMode::poly) {
            const int idx = allocateVoice(note, ch);
            const bool shouldGlide = (gMode == GlideMode::always) && hasLastNote;
            triggerVoice(idx, note, velocity, ch, /*legatoSlide=*/false, shouldGlide,
                         static_cast<double>(lastMidiNote));
            return;
        }

        // Mono / Legato mode uses voice 0 with NoteStack memory.
        const bool hadHeld = monoStack.top().note >= 0;
        monoStack.push(note, ch, std::clamp(velocity, 0.01f, 1.0f));
        auto& v0 = voices[0];
        const bool legatoNoRetrig = (vMode == VoiceMode::legato) && hadHeld && v0.active;
        const bool shouldGlide = ((gMode == GlideMode::always) && hasLastNote) || (hadHeld && v0.active);
        const double glideFrom = v0.active ? v0.currentPitch : static_cast<double>(lastMidiNote);
        triggerVoice(0, note, velocity, ch, legatoNoRetrig, shouldGlide, glideFrom);
    }

    bool resumeMono(VoiceMode vMode) noexcept HBA_NONBLOCKING {
        const auto top = monoStack.top();
        if (top.note < 0)
            return false;
        auto& v = voices[0];
        v.midiNote = top.note;
        v.memberChannel = top.channel;
        v.targetPitch = static_cast<double>(top.note);
        v.held = true;
        v.sustained = false;
        v.velocity = top.velocity;
        v.notePressure = top.pressure;
        if (vMode == VoiceMode::mono) {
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
            if (sustainDown && ch != kAudition) {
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
                if (sustainDown && ch != kAudition) {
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
        noteOn(note, velocity, member, lastVoiceMode, lastGlideMode);
    }

    void releaseKey(int note, int member) noexcept HBA_NONBLOCKING { noteOff(note, member, lastVoiceMode); }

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
                if (vMode != VoiceMode::poly)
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

    void setSustain(bool down) noexcept HBA_NONBLOCKING {
        // Sustain pedal release handling
        if (sustainDown && !down) {
            sustainDown = false;
            bool releasedAny = false;
            bool anyHeld = false;
            for (auto& v : voices) {
                if (v.active && v.sustained) {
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
        } else {
            sustainDown = down;
        }
    }

    void setVoicing(VoiceMode mode, GlideMode glide) noexcept HBA_NONBLOCKING {
        if ((mode == VoiceMode::poly) != (lastVoiceMode == VoiceMode::poly)) {
            // Old notes can no longer be matched by the other allocator's release path.
            allNotesOff(false);
            touchWasActive = false;
            touchNoteCount = 0;
        }
        lastVoiceMode = mode;
        lastGlideMode = glide;
    }

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples, OutputSlice slice) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (numSamples <= 0 || outL == nullptr || outR == nullptr)
            return;

        setSustain(expression.sustain);

        const auto vMode = static_cast<VoiceMode>(params.choice(ParamId::voiceMode));
        const auto gMode = static_cast<GlideMode>(params.choice(ParamId::glideMode));
        setVoicing(vMode, gMode);
        syncTouchPlay(vMode);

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
            decim2Sub.reset();
            decim4Sub.reset();
            for (auto& v : voices)
                v.ready = 0;
            untilControl = kControlBlock;
            activeOs = os;
        }

        const double osSr = sampleRate * static_cast<double>(os);
        const double bpm =
            (transport.bpm >= 20.0 && transport.bpm <= 400.0 && std::isfinite(transport.bpm)) ? transport.bpm : 120.0;
        lastBpm.store(bpm, std::memory_order_relaxed);
        const double beatsPerSample = bpm / (60.0 * sampleRate);
        if (transport.playing)
            internalPpq = transport.ppq;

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

        const bool echoSync = params.on(ParamId::echoSync);
        const int echoDiv = params.choice(ParamId::echoDiv);
        const bool limitOn = params.on(ParamId::limit);
        const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));
        const double bendRangeSt =
            static_cast<double>(kBendSemitones[static_cast<std::size_t>(params.choice(ParamId::bendRange))]);
        const double octShiftSt = 12.0 * std::round(static_cast<double>(params[ParamId::octave]));
        const Voice* lead = nullptr;
        const double gainAlpha = 1.0 - std::exp(-1.0 / (0.005 * sampleRate));
        const double paramAlpha = 1.0 - std::exp(-1.0 / (0.0015 * sampleRate));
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

        const double masterBendSt =
            expression.hasMasterBendSt ? expression.masterBendSt : expression.pitchBend * bendRangeSt;
        const double voiceTrim = vMode == VoiceMode::poly ? .28 : .36;
        int pos = 0;
        while (pos < numSamples) {
            const int chunk = std::min(untilControl, numSamples - pos);
            const double dtSec = static_cast<double>(chunk) / sampleRate;
            // Refresh lead-voice sources every 32-sample control chunk and clear envelopes when idle.
            lead = latestVoice();
            if (untilControl == kControlBlock || newNote) {
                newNote = false;
                for (int m = 0; m < kMacroCount; ++m)
                    modSources[static_cast<std::size_t>(macroSource(m))] = params[macroParam(m)];
                modSources[static_cast<std::size_t>(ModSource::wheel)] = expression.modWheel;
                if (lead) {
                    voiceSources(modSources, *lead);
                } else {
                    modSources[static_cast<std::size_t>(ModSource::fltEnv)] = 0.0;
                    modSources[static_cast<std::size_t>(ModSource::modEnv)] = 0.0;
                    modSources[static_cast<std::size_t>(ModSource::vel)] = 0.0;
                    modSources[static_cast<std::size_t>(ModSource::voiceRnd)] = 0.0;
                    modSources[static_cast<std::size_t>(ModSource::key)] = 0.0;
                    modSources[static_cast<std::size_t>(ModSource::pressure)] = expression.pressure;
                    modSources[static_cast<std::size_t>(ModSource::slide)] = expression.slide;
                    modSources[static_cast<std::size_t>(ModSource::bend)] = expression.pitchBend;
                }

                // Advance Motion clock & evaluate all 4 Motion modulators + matrix sums once per control sub-block.
                laneClock.hostPpq =
                    transport.playing ? (transport.ppq + beatsPerSample * static_cast<double>(pos)) : internalPpq;
                laneClock.freeSec = freeClockSec;
                lastLiveMods = hba::core::runModulators<MotionTraits>(params, routes, modCurves, laneClock, modSources,
                                                                      motionScale);
                lastSums = Matrix::sums(routes, modSources, lastSends);
            }

            auto mv = [&](ParamId id) noexcept HBA_NONBLOCKING -> double {
                return Matrix::moved(params, lastSums, id);
            };

            VoiceBlock mix;
            const Params played = lead ? Matrix::apply(params, lastSums) : params;
            for (auto& v : voices) {
                if (!v.active)
                    continue;
                // A short callback consumes part of the current spectral frame,
                // never another random draw or envelope update for each partial.
                if (v.ready == 0) {
                    Params vp = played;
                    if (hasVoiceRoutes && &v != lead) {
                        ModSourceValues vs = modSources;
                        voiceSources(vs, v);
                        vp = Matrix::apply(params, Matrix::sums(routes, vs));
                    }

                    using P = ParamId;
                    v.amp = makeAdsrCoefs(sampleRate, vp[P::ampAttack], vp[P::ampDecay], vp[P::ampSustain],
                                          vp[P::ampRelease]);
                    v.flt = makeAdsrCoefs(sampleRate, vp[P::fltAttack], vp[P::fltDecay], vp[P::fltSustain],
                                          vp[P::fltRelease]);
                    v.mod = makeAdsrCoefs(sampleRate, vp[P::modAttack], vp[P::modDecay], vp[P::modSustain],
                                          vp[P::modRelease]);
                    const double interval = static_cast<double>(untilControl) / sampleRate;
                    // The kit's glide graph reaches 90% of the interval at the stated time.
                    const double glide = vp[P::glideMs] * .001;
                    const double glideStep = glide < .00025 ? 1. : 1. - std::exp(-2.302585092994046 * interval / glide);
                    v.currentPitch += (v.targetPitch - v.currentPitch) * glideStep;
                    const double member =
                        v.memberChannel > 1 ? chBendSt[static_cast<std::size_t>(v.memberChannel)] : 0.;
                    const auto pitch = v.currentPitch + octShiftSt + masterBendSt + member;
                    const auto hz = static_cast<float>(440. * std::exp2((pitch - 69.) / 12.));
                    v.bank.frame = spectral::render(lattice, vp, hz, static_cast<float>(sampleRate), image,
                                                    static_cast<float>(v.fltEnv.level()), static_cast<float>(v.scan),
                                                    static_cast<float>(v.phaser));
                    v.bank.render(lattice, vp, static_cast<float>(v.orbit), static_cast<std::size_t>(untilControl * os),
                                  osSr, v.audio);
                    v.scan = hba::dsp::frac(v.scan + interval * vp[P::scanRate]);
                    v.phaser = hba::dsp::frac(v.phaser + interval * vp[P::phaserRate]);
                    v.orbit = hba::dsp::frac(v.orbit + interval * vp[P::orbit]);
                    v.read = 0;
                    v.ready = untilControl;
                    v.velocitySensitivity = vp[P::velToAmp];
                }
                const double velocityLevel = 1. - v.velocitySensitivity * (1. - v.velocity);
                for (int n = 0; n < chunk; ++n) {
                    const double ae = v.ampEnv.tick(v.amp.rates, v.amp.sus);
                    const double fe = v.fltEnv.tick(v.flt.rates, v.flt.sus);
                    const double me = v.modEnv.tick(v.mod.rates, v.mod.sus);
                    totals.peakAmpEnv = std::max(totals.peakAmpEnv, ae);
                    totals.peakFltEnv = std::max(totals.peakFltEnv, fe);
                    totals.peakModEnv = std::max(totals.peakModEnv, me);
                    const float gain =
                        static_cast<float>(ae * voiceTrim * v.velocityGain.step(velocityLevel, paramAlpha));
                    for (int sub = 0; sub < os; ++sub) {
                        const auto i = static_cast<std::size_t>(n * os + sub);
                        mix.left[i] += v.audio.left[v.read + i] * gain;
                        mix.right[i] += v.audio.right[v.read + i] * gain;
                        mix.anchor[i] += v.audio.anchor[v.read + i] * gain;
                    }
                }
                v.read += static_cast<std::size_t>(chunk * os);
                v.ready -= chunk;
                v.active = v.ampEnv.active();
            }

            const double chorusMix = std::clamp(mv(ParamId::chorusMix), 0.0, 1.0);
            const double chorusDepth = std::clamp(mv(ParamId::chorusDepth), 0.0, 1.0);
            const double chorusRate = std::clamp(mv(ParamId::chorusRate), 0.05, 5.0);
            const double echoMix = std::clamp(mv(ParamId::echoMix), 0.0, 1.0);
            const double echoFb = std::clamp(mv(ParamId::echoFeedback), 0.0, 0.90);
            const double echoDiff = std::clamp(mv(ParamId::echoDiffusion), 0.0, 1.0);
            const double echoDamp = std::clamp(mv(ParamId::echoDamp), 0.0, 1.0);
            const double echoSec = echoSync ? (kEchoDivQuarters[static_cast<std::size_t>(echoDiv)] * (60.0 / bpm))
                                            : (std::clamp(mv(ParamId::echoTime), 40.0, 1200.0) * 0.001);
            const double feedback = echoFeedback(echoFb, echoDiff);
            const double targetOutGain = hba::dsp::dbToGain(mv(ParamId::outputGain));
            if (!spaceSmoothInit) {
                smoothChorusMix = chorusMix;
                smoothEchoMix = echoMix;
                smoothOutGain = targetOutGain;
                spaceSmoothInit = true;
            }

            for (int n = 0; n < chunk; ++n) {
                const auto i = static_cast<std::size_t>(n * os);
                auto down = [&](float* in, hba::dsp::Decimator& twice,
                                hba::dsp::Decimator& four) noexcept HBA_NONBLOCKING {
                    return os == 4 ? four.process(in + i) : os == 2 ? twice.process(in + i) : in[i];
                };
                double sampleL = down(mix.left.data(), decim2L, decim4L);
                double sampleR = down(mix.right.data(), decim2R, decim4R);
                const double anchor = down(mix.anchor.data(), decim2Sub, decim4Sub);
                smoothChorusMix += paramAlpha * (chorusMix - smoothChorusMix);
                smoothEchoMix += paramAlpha * (echoMix - smoothEchoMix);
                ensemble.process(sampleRate, smoothChorusMix, chorusDepth, chorusRate, sampleL, sampleR);
                echo.process(sampleRate, smoothEchoMix, echoSec, feedback, echoDiff, echoDamp, sampleL, sampleR);

                // Sample-rate-invariant smooth output gain trim (~5 ms)
                smoothOutGain += gainAlpha * (targetOutGain - smoothOutGain);
                sampleL = (sampleL + anchor) * smoothOutGain;
                sampleR = (sampleR + anchor) * smoothOutGain;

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
                spectrum.push(0.5f * (fL + fR));
            }

            freeClockSec += dtSec;
            internalPpq += beatsPerSample * static_cast<double>(chunk);
            laneClock.noteSec += dtSec;
            laneClock.notePpq += beatsPerSample * static_cast<double>(chunk);

            pos += chunk;
            untilControl -= chunk;
            if (untilControl == 0)
                untilControl = kControlBlock;
        }

        // Update TelemetrySnapshot (lock-free, no allocation)
        meters = totals;
        telemetry.peakL = totals.peakL;
        telemetry.peakR = totals.peakR;
        telemetry.limiterGrDb = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, totals.worstGr)));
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
        telemetry.activeVoices = activeCount;
        telemetry.active = (activeCount > 0) || (totals.peakL > 1.0e-4f) || (totals.peakR > 1.0e-4f);
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.oversampling = activeOs;
        telemetry.spectrum = spectrum.smoothed;
        // A release can finish inside the final control chunk. The display's
        // sources and clocks must then belong to the voice behind its partials.
        const Voice* newest = latestVoice();
        auto reported = modSources;
        auto sums = lastSums;
        auto sends = lastSends;
        if (newest && newest != lead) {
            voiceSources(reported, *newest);
            sums = Matrix::sums(routes, reported, sends);
        }
        telemetry.modulated = Matrix::apply(params, sums);
        // Populate Motion modulator telemetry for the UI curves and live playheads
        telemetry.modSends = sends;
        for (int s = 0; s < kModSourceCount; ++s)
            telemetry.source[static_cast<std::size_t>(s)] = static_cast<float>(reported[static_cast<std::size_t>(s)]);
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

        static_cast<PartialFrame&>(telemetry) = newest ? newest->bank.frame : PartialFrame{};
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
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

void Engine::setImage(const SpectralImage* image) noexcept HBA_NONBLOCKING { impl_->image = image; }

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept HBA_NONBLOCKING {
    impl_->setVoicing(voiceMode, glideMode);
}

void Engine::prepareInput(const Params& params, const Transport&) noexcept HBA_NONBLOCKING {
    impl_->setVoicing(static_cast<VoiceMode>(params.choice(ParamId::voiceMode)),
                      static_cast<GlideMode>(params.choice(ParamId::glideMode)));
}

void Engine::noteOn(int midiNote, float velocity, int memberChannel) noexcept HBA_NONBLOCKING {
    impl_->pressKey(std::clamp(midiNote, 0, 127), velocity, std::clamp(memberChannel, 1, 16));
}

void Engine::noteOff(int midiNote, int memberChannel) noexcept HBA_NONBLOCKING {
    impl_->releaseKey(std::clamp(midiNote, 0, 127), std::clamp(memberChannel, 1, 16));
}

void Engine::allNotesOff(int member) noexcept HBA_NONBLOCKING { impl_->allNotesOff(true, member); }

void Engine::setSustain(bool down) noexcept HBA_NONBLOCKING { impl_->setSustain(down); }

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
    impl_->monoStack.setPressure(note, p, member);
    for (auto& v : impl_->voices) {
        if (v.active && v.memberChannel != kAudition && v.midiNote == note &&
            (member == 0 || v.memberChannel == member))
            v.notePressure = p;
    }
}

void Engine::clearNotePressures(int member) noexcept HBA_NONBLOCKING {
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
    const auto maximum = [&](ParamId id) noexcept HBA_NONBLOCKING {
        ModSums upper{};
        if (const auto dest = Matrix::destFor(id))
            upper[static_cast<std::size_t>(*dest)] = Matrix::bounds(routes, *dest).second;
        return Matrix::moved(params, upper, id);
    };
    // The release control times a 60 dB drop. A voice is freed at -80 dB.
    const double release = maximum(ParamId::ampRelease) * 0.001 * (4.0 / 3.0);
    double tail = release + 0.05;
    if (maximum(ParamId::echoMix) > 0.0) {
        const double depth = maximum(ParamId::echoDiffusion);
        const double fb = std::min(.90, maximum(ParamId::echoFeedback) * echoReturnBound(depth));
        const double bpm = impl_->lastBpm.load(std::memory_order_relaxed);
        const int echoDiv = params.choice(ParamId::echoDiv);
        const double delaySec = params.on(ParamId::echoSync)
                                    ? (kEchoDivQuarters[static_cast<std::size_t>(echoDiv)] * (60.0 / bpm))
                                    : (maximum(ParamId::echoTime) * 0.001);
        // Allow 120 dB of decay for a -90 dBFS floor after output gain, even
        // with the longer of the two alternating taps and the diffuser open.
        const double repeats = fb > 0. ? 1. + std::ceil(-6.0 / std::log10(fb)) : 1.;
        const double longest = delaySec * std::max(1., HadamardCrystalEcho::kRightTime);
        const double diffusion = .62 * depth;
        const double smear = diffusion > 0. ? HadamardCrystalEcho::kDiffLens.back() / 48000. : 0.;
        tail += (longest + smear) * repeats;
        if (diffusion > 0.)
            tail += smear * std::ceil(-6.0 / std::log10(diffusion));
    }
    return tail;
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

} // namespace so
