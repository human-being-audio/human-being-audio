// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor 12-Voice Polyphonic / Paraphonic / Mono / Legato Synthesizer Engine.
// Complex Oscillator + ADAA2 Wavefolder + Nonlinear CdS Vactrol LPG + ZDF Diode-Acid Filter + 32-Step Polymetric Seq.
#include "vr/engine.h"

#include "acid_filter.h"
#include "oscillator.h"
#include "sequencer_runtime.h"
#include "space_fx.h"
#include "vactrol_lpg.h"
#include "vr/preset.h"
#include "wavefolder.h"

#include <hba/core/motion.h>
#include <hba/dsp/adsr.h>
#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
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

namespace vr {

namespace {

inline constexpr int kMaxUnison = 5;
inline constexpr int kControlBlock = 32;

inline constexpr std::array<std::array<double, kMaxUnison>, 4> kUnisonDetuneTable{{
    {0.0, 0.0, 0.0, 0.0, 0.0},
    {-0.65, 0.65, 0.0, 0.0, 0.0},
    {-1.0, 0.0, 1.0, 0.0, 0.0},
    {-1.0, -0.46, 0.0, 0.46, 1.0},
}};

inline constexpr std::array<std::array<double, kMaxUnison>, 4> kUnisonPanTable{{
    {0.0, 0.0, 0.0, 0.0, 0.0},
    {-0.65, 0.65, 0.0, 0.0, 0.0},
    {-0.80, 0.0, 0.80, 0.0, 0.0},
    {-0.90, -0.45, 0.0, 0.45, 0.90},
}};

struct AdsrCoefs {
    double atk = 0.01;
    double dec = 0.001;
    double sus = 0.7;
    double susSmooth = 0.001;
    double rel = 0.001;
};

inline AdsrCoefs makeAdsrCoefs(double sr, double atkMs, double decMs, double sus,
                               double relMs) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sr);
    AdsrCoefs c{};
    c.atk = 1.0 - std::exp(-1.6094379124341003 / (std::max(0.0005, atkMs * 0.001) * fs));
    c.dec = 1.0 - std::exp(-4.605170185988091 / (std::max(0.005, decMs * 0.001) * fs));
    c.sus = std::clamp(sus, 0.0, 1.0);
    c.susSmooth = 1.0 - std::exp(-1.0 / (0.015 * fs));
    c.rel = 1.0 - std::exp(-6.907755278982137 / (std::max(0.005, relMs * 0.001) * fs));
    return c;
}

struct AdsrEnv {
    enum class Stage : std::uint8_t { idle, attack, decay, sustain, release };
    Stage stage = Stage::idle;
    double value = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        stage = Stage::idle;
        value = 0.0;
    }
    double lift = 1.0;
    void setReleaseVelocity(float velocity) noexcept HBA_NONBLOCKING { lift = hba::dsp::liftRate(velocity); }
    void trigger() noexcept HBA_NONBLOCKING {
        lift = 1.0;
        stage = Stage::attack;
    }
    void release() noexcept HBA_NONBLOCKING {
        if (stage != Stage::idle)
            stage = Stage::release;
    }
    bool active() const noexcept HBA_NONBLOCKING { return stage != Stage::idle; }

    double tick(const AdsrCoefs& c) noexcept HBA_NONBLOCKING {
        switch (stage) {
        case Stage::idle:
            value = 0.0;
            return 0.0;
        case Stage::attack:
            value += (1.25 - value) * c.atk;
            if (value >= 1.0) {
                value = 1.0;
                stage = Stage::decay;
            }
            return value;
        case Stage::decay:
            value += (c.sus - value) * c.dec;
            if (std::abs(value - c.sus) < 1.0e-4) {
                value = c.sus;
                stage = Stage::sustain;
            }
            return value;
        case Stage::sustain:
            value += (c.sus - value) * c.susSmooth;
            return value;
        case Stage::release:
            value += (0.0 - value) * std::min(1.0, c.rel * lift);
            if (value <= 1.0e-4) {
                value = 0.0;
                stage = Stage::idle;
            }
            return value;
        }
        return 0.0;
    }
};

// The rate the factory presets' noise is voiced at: 48 kHz and 2x.
constexpr double kNoiseHz = 96000.0;

struct Voice {
    bool active = false;
    bool gate = false;
    bool sustained = false;
    int midiNote = 60;
    int sourceNote = 60;
    int memberChannel = 1;
    std::uint64_t age = 0;

    double velocity = 0.8;
    double playedVelocity = 0.8; // a fresh note's own; one that carries the sound on is eased to
    double voiceRnd = 0.0;
    double currentNotePitch = 60.0;
    double targetNotePitch = 60.0;
    double slideRateMs = -1.0;
    double pitchPunchEnv = 0.0;
    double subPhase = 0.0;
    int lastUniCount = 1;

    // 303/SBS Wow-Capacitor Accent Surge (accumulates across consecutive accented notes!)
    double accentCap = 0.0;
    double stepFoldLock = 0.0;
    double stepCutLock = 0.0;
    double stepPingLock = 0.0;

    // Per-voice noise LFSR
    std::uint32_t noiseState = 0x13579BDFu;
    double noiseBurstEnv = 0.0;
    double noiseHeld = 0.0;
    double noiseLeft = 0.0;

    AdsrEnv ampEnv{};
    AdsrEnv modEnv{};

    std::array<dsp::ComplexOscLayer, kMaxUnison> osc{};
    dsp::Adaa2Wavefolder folderL{};
    dsp::Adaa2Wavefolder folderR{};
    dsp::VactrolLpg lpgL{};
    dsp::VactrolLpg lpgR{};
    dsp::AcidFilter acidL{};
    dsp::AcidFilter acidR{};

    double lastFoldSample = 0.0;
    double releaseFloorCap = 0.0;
    double lastOutL = 0.0;
    double lastOutR = 0.0;
    double lastSub = 0.0;
    // Poly: the gain the voice last played at, and what is left of it above or below the gain of its key struck again.
    double lastGain = 0.0;
    double gainSlip = 0.0;
    bool struckAgain = false;
    // Para: how much of the voice leaves by a gate of its own (lpgL's cell), and not by the shared one. 1 once let go.
    double ownGate = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        active = false;
        gate = false;
        sustained = false;
        midiNote = 60;
        memberChannel = 1;
        age = 0;
        velocity = 0.8;
        playedVelocity = 0.8;
        currentNotePitch = 60.0;
        targetNotePitch = 60.0;
        slideRateMs = -1.0;
        pitchPunchEnv = 0.0;
        subPhase = 0.0;
        lastUniCount = 1;
        accentCap = 0.0;
        stepFoldLock = 0.0;
        stepCutLock = 0.0;
        stepPingLock = 0.0;
        noiseBurstEnv = 0.0;
        noiseHeld = 0.0;
        noiseLeft = 0.0;
        ampEnv.reset();
        modEnv.reset();
        for (int u = 0; u < kMaxUnison; ++u)
            osc[static_cast<std::size_t>(u)].reset(0.0);
        folderL.reset();
        folderR.reset();
        lpgL.reset();
        lpgR.reset();
        acidL.reset();
        acidR.reset();
        lastFoldSample = 0.0;
        releaseFloorCap = 0.0;
        lastOutL = 0.0;
        lastOutR = 0.0;
        lastSub = 0.0;
        lastGain = 0.0;
        gainSlip = 0.0;
        struckAgain = false;
        ownGate = 0.0;
    }

    // From here the voice fades by itself, whatever is struck or held on the shared gate.
    void leaveSharedGate(const dsp::VactrolLpg& shared) noexcept HBA_NONBLOCKING {
        lpgL.blendCell(shared, ownGate);
        ownGate = 1.0;
    }

    // The mean, over one sample, of a noise that takes a new value kNoiseHz times a second: `draws` of them. Its level
    // per hertz and its peaks, which the wavefolder answers to, are then the same at every rate.
    double nextNoise(double draws) noexcept HBA_NONBLOCKING {
        double sum = 0.0;
        double left = draws;
        while (left > noiseLeft) {
            sum += noiseHeld * noiseLeft;
            left -= noiseLeft;
            noiseState ^= noiseState << 13u;
            noiseState ^= noiseState >> 17u;
            noiseState ^= noiseState << 5u;
            noiseHeld = static_cast<double>(static_cast<std::int32_t>(noiseState)) * (1.0 / 2147483648.0);
            noiseLeft = 1.0;
        }
        noiseLeft -= left;
        return (sum + noiseHeld * left) / draws;
    }
};

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int maxBlockSize = 512;
    std::atomic<int> osOverride{0};
    std::atomic<double> lastBpm{120.0};
    int activeOs = 2;

    hba::dsp::Decimator decim2L{};
    hba::dsp::Decimator decim2R{};
    hba::dsp::Decimator decim4L{};
    hba::dsp::Decimator decim4R{};

    VoiceMode voiceMode = VoiceMode::poly;
    GlideMode glideMode = GlideMode::legato;
    int lastPlayedMidiNote = 60;
    bool hasLastNote = false;
    std::uint64_t noteAgeCounter = 0;

    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    SeqPattern sequence = defaultSeqPattern();

    dsp::SequencerRuntime seq{};
    dsp::SpaceFx space{};
    hba::dsp::MemberNotes memberNotes{};
    hba::dsp::LogSpectrum<kTelemetrySpecBins, 256> spectrum{};

    // Shared filter/LPG for Paraphonic mode
    dsp::VactrolLpg paraLpgL{};
    dsp::VactrolLpg paraLpgR{};
    dsp::AcidFilter paraAcidL{};
    dsp::AcidFilter paraAcidR{};
    double paraBaseHz = 420.0; // the shared gate's resting cutoff, as modulated

    std::array<Voice, kMaxVoices> voices{};

    // MPE & per-channel expression
    float memberBendRange = 48.0f;
    std::array<float, 17> chanBendSt{};
    std::array<float, 17> chanPressure{};
    std::array<float, 17> chanSlide{};
    hba::dsp::KeyPressures notePressure{};
    hba::dsp::MemberPedals pedals{};

    // Touch Play audition state
    bool touchActive = false;
    std::array<int, 4> touchNotes{};
    int touchNoteCount = 0;

    // Motion clocks & previous modulator sources
    hba::dsp::LaneClock laneClock{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};
    double internalBeatPos = 0.0;
    double freePhaseSec = 0.0;
    double retrigSec = 0.0;
    ModSourceValues lastGlobalSources{};
    // The route sums the sequencer plays by: the last chunk's, as this one's read what it strikes.
    Matrix::Sums lastGlobalSums{};
    bool hasGlobalSums = false;

    // Manual PING latch (lock-free atomic audio-thread accumulator)
    std::atomic<float> pendingPing{0.0f};
    double paraAcidEnergy = 0.0;

    // 4 ms voice-steal de-click fade bus (zero-allocation, nonblocking): what the stolen voices put out past their gate
    double stealFadeL = 0.0;
    double stealFadeR = 0.0;
    double stealFadeSub = 0.0;
    // and, in Para, before it: the half of the parallel route the gate doesn't touch
    double stealFadeDryL = 0.0;
    double stealFadeDryR = 0.0;
    int stealFadeSamples = 0;
    int stealFadeTotal = 1;

    // Telemetry capture buffers
    TelemetrySnapshot snap{};
    int waveWritePos = 0;
    int foldWritePos = 0;
    double visualPhaseSpin = 0.0;
    double corrNum = 0.0;
    double corrDenL = 1.0e-6;
    double corrDenR = 1.0e-6;

    Impl() {
        for (int i = 0; i < kMaxVoices; ++i) {
            const double spread = (static_cast<double>(i) / static_cast<double>(kMaxVoices - 1)) * 2.0 - 1.0;
            voices[static_cast<std::size_t>(i)].voiceRnd = spread;
            voices[static_cast<std::size_t>(i)].noiseState =
                0x13579BDFu ^ (static_cast<std::uint32_t>(i) * 2654435761u);
        }
    }

    void prepare(double sr, int blockSize) {
        sampleRate = std::max(8000.0, sr);
        maxBlockSize = std::max(16, blockSize);
        const int ov = osOverride.load(std::memory_order_relaxed);
        activeOs = (ov == 1 || ov == 2 || ov == 4) ? ov : 2;
        decim2L.prepare(2);
        decim2R.prepare(2);
        decim4L.prepare(4);
        decim4R.prepare(4);
        space.prepare(sampleRate);
        spectrum.prepare(sampleRate);
        snap.sampleRate = static_cast<float>(sampleRate);
        snap.oversampling = activeOs;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& v : voices)
            v.reset();
        decim2L.reset();
        decim2R.reset();
        decim4L.reset();
        decim4R.reset();
        paraLpgL.reset();
        paraLpgR.reset();
        paraAcidL.reset();
        paraAcidR.reset();
        seq.reset();
        space.reset();
        memberNotes.clear();
        spectrum.reset();
        for (auto& x : chanBendSt)
            x = 0.0f;
        for (auto& x : chanPressure)
            x = 0.0f;
        for (auto& x : chanSlide)
            x = 0.0f;
        notePressure.clear();
        pedals = {};
        touchActive = false;
        touchNoteCount = 0;
        hasLastNote = false;
        noteAgeCounter = 0;
        internalBeatPos = 0.0;
        freePhaseSec = 0.0;
        laneClock = {};
        modPlayback = {};
        retrigSec = 0.0;
        pendingPing.store(0.0f, std::memory_order_relaxed);
        paraAcidEnergy = 0.0;
        clearStealFade();
        stealFadeSamples = 0;
        stealFadeTotal = 1;
        for (auto& x : lastGlobalSources)
            x = 0.0;
        lastGlobalSums = {};
        hasGlobalSums = false;
        waveWritePos = 0;
        foldWritePos = 0;
        visualPhaseSpin = 0.0;
        corrNum = 0.0;
        corrDenL = 1.0e-6;
        corrDenR = 1.0e-6;
        snap = TelemetrySnapshot{};
        snap.sampleRate = static_cast<float>(sampleRate);
        snap.oversampling = activeOs;
    }

    void clearStealFade() noexcept HBA_NONBLOCKING {
        stealFadeL = stealFadeR = stealFadeSub = 0.0;
        stealFadeDryL = stealFadeDryR = 0.0;
    }

    // The gate a Para voice leaves by.
    double paraConductance(const Voice& v) const noexcept HBA_NONBLOCKING {
        return paraLpgL.conductance + v.ownGate * (v.lpgL.conductance - paraLpgL.conductance);
    }

    // The last key played, whose pitch, velocity and locks the shared filter follows even after it has faded.
    const Voice& newestVoice() const noexcept HBA_NONBLOCKING {
        const Voice* newest = &voices[0];
        for (const auto& v : voices)
            if (v.age > newest->age)
                newest = &v;
        return *newest;
    }

    void resetExpression() noexcept HBA_NONBLOCKING {
        for (auto& x : chanBendSt)
            x = 0.0f;
        for (auto& x : chanPressure)
            x = 0.0f;
        for (auto& x : chanSlide)
            x = 0.0f;
        notePressure.clear();
        pedals = {};
    }

    void setOsFactor(int desired) noexcept HBA_NONBLOCKING {
        const int f = (desired == 1 || desired == 2 || desired == 4) ? desired : 2;
        if (f == activeOs)
            return;
        activeOs = f;
        decim2L.reset();
        decim2R.reset();
        decim4L.reset();
        decim4R.reset();
        paraAcidL.reset();
        paraAcidR.reset();
        for (auto& v : voices) {
            for (int u = 0; u < kMaxUnison; ++u)
                v.osc[static_cast<std::size_t>(u)].fbLine.reset();
            v.acidL.reset();
            v.acidR.reset();
        }
        snap.oversampling = activeOs;
    }

    void syncParams(const Params& params) noexcept HBA_NONBLOCKING {
        const auto prevSeqMode =
            hasLastParams ? static_cast<SeqMode>(lastParams.choice(ParamId::seqMode)) : SeqMode::off;
        const auto curSeqMode = static_cast<SeqMode>(params.choice(ParamId::seqMode));
        if (prevSeqMode != SeqMode::off && curSeqMode == SeqMode::off) {
            dsp::SeqEventQueue releaseQ{};
            seq.clearAll(releaseQ);
            for (int i = 0; i < releaseQ.count; ++i) {
                const auto& ev = releaseQ.items[static_cast<std::size_t>(i)];
                if (ev.kind == dsp::SeqEvent::Kind::noteOff)
                    voiceNoteOff(ev.midiNote, ev.key.member, false, false);
            }
        } else if (prevSeqMode == SeqMode::off && curSeqMode != SeqMode::off) {
            // Leaving direct keyboard play into Seq/Arp: release direct gated voices so held keys cannot hang!
            memberNotes.clear();
            for (auto& v : voices) {
                if (v.active && v.gate)
                    releaseVoice(v);
            }
        }

        const auto prevVoiceMode = voiceMode;
        const auto curVoiceMode = static_cast<VoiceMode>(params.choice(ParamId::voiceMode));
        if (curVoiceMode != prevVoiceMode) {
            if (curVoiceMode == VoiceMode::mono || curVoiceMode == VoiceMode::legato) {
                for (int i = 1; i < kMaxVoices; ++i) {
                    auto& v = voices[static_cast<std::size_t>(i)];
                    if (v.active && v.gate)
                        releaseVoice(v);
                }
            }
            if (curVoiceMode == VoiceMode::para && prevVoiceMode != VoiceMode::para) {
                paraLpgL.reset();
                paraLpgR.reset();
                for (auto& v : voices) {
                    if (!v.active)
                        continue;
                    paraLpgL.raiseCell(v.lpgL);
                    v.ownGate = v.gate ? 0.0 : 1.0;
                }
                paraAcidL.reset();
                paraAcidR.reset();
                paraAcidEnergy = 0.0;
            } else if (prevVoiceMode == VoiceMode::para && curVoiceMode != VoiceMode::para) {
                for (auto& v : voices) {
                    if (v.active) {
                        v.leaveSharedGate(paraLpgL);
                        v.lpgL.ic1 = v.lpgL.ic2 = 0.0;
                        v.lpgR.reset();
                    }
                }
                paraLpgL.reset();
                paraLpgR.reset();
                paraAcidL.reset();
                paraAcidR.reset();
                paraAcidEnergy = 0.0;
            }
        }
        voiceMode = curVoiceMode;
        glideMode = static_cast<GlideMode>(params.choice(ParamId::glideMode));
        lastParams = params;
        hasLastParams = true;
    }

    // Trigger a synth voice directly (bypassing sequencer routing). Returns chosen voice index.
    std::size_t voiceNoteOn(int midiNote, float velocity, int memberChannel, bool accent = false, bool slide = false,
                            float foldLock = 0.0f, float cutLock = 0.0f, float pingLock = 0.0f,
                            double slideMsOverride = -1.0) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const double vel = std::clamp(static_cast<double>(velocity), 0.01, 1.0);
        const int ch = std::clamp(memberChannel, 0, 16);

        const bool isMono = (voiceMode == VoiceMode::mono || voiceMode == VoiceMode::legato);
        std::size_t idx = 0;

        if (isMono) {
            idx = 0;
        } else {
            idx = hba::dsp::chooseVoice(
                voices,
                [note, ch](const Voice& v) noexcept HBA_NONBLOCKING {
                    return v.active && v.midiNote == note && v.memberChannel == ch;
                },
                [](const Voice& v) noexcept HBA_NONBLOCKING { return !v.active; },
                [](const Voice& v) noexcept HBA_NONBLOCKING {
                    return std::tuple<int, double, std::uint64_t>{v.gate ? 1 : 0, v.ampEnv.value, v.age};
                });
        }

        Voice& v = voices[idx];
        const bool sameVoiceNote = v.active && v.midiNote == note && v.memberChannel == ch;
        const bool wasGated = v.active && v.gate;
        const bool isSteal = v.active && !isMono && !sameVoiceNote;
        const bool doLegato = wasGated && (slide || (voiceMode == VoiceMode::legato && isMono));
        const bool shouldGlide = slide || (glideMode == GlideMode::always && hasLastNote) ||
                                 (glideMode == GlideMode::legato && wasGated && (isMono || sameVoiceNote));

        if (!v.active || isSteal) {
            if (isSteal &&
                (std::abs(v.lastOutL) > 1.0e-5 || std::abs(v.lastOutR) > 1.0e-5 || std::abs(v.lastSub) > 1.0e-5)) {
                const double gate = voiceMode == VoiceMode::para
                                        ? law::vactrolVcaGain(static_cast<LpgMode>(lastParams.choice(ParamId::lpgMode)),
                                                              paraBaseHz, paraConductance(v))
                                        : 1.0;
                stealFadeL += v.lastOutL * gate;
                stealFadeR += v.lastOutR * gate;
                stealFadeSub += v.lastSub * gate;
                stealFadeDryL += v.lastOutL;
                stealFadeDryR += v.lastOutR;
                stealFadeTotal = std::max(1, static_cast<int>(sampleRate * static_cast<double>(activeOs) * 0.004));
                stealFadeSamples = stealFadeTotal;
            }
            v.reset();
            for (int u = 0; u < kMaxUnison; ++u) {
                const double phaseOff = static_cast<double>(u) * 0.193 + static_cast<double>(idx) * 0.071;
                v.osc[static_cast<std::size_t>(u)].reset(phaseOff);
            }
        }

        v.struckAgain = voiceMode != VoiceMode::para && v.active;
        if (!v.active)
            v.playedVelocity = vel;
        v.active = true;
        v.gate = true;
        v.sustained = false;
        v.midiNote = note;
        v.sourceNote = note;
        v.memberChannel = ch;
        v.age = ++noteAgeCounter;
        v.velocity = vel;
        v.targetNotePitch = static_cast<double>(note);
        if (!shouldGlide) {
            v.currentNotePitch = static_cast<double>(note);
        } else if ((!wasGated || isSteal) && hasLastNote) {
            v.currentNotePitch = static_cast<double>(lastPlayedMidiNote);
        }
        v.slideRateMs = slideMsOverride;
        v.stepFoldLock = static_cast<double>(foldLock);
        v.stepCutLock = static_cast<double>(cutLock);
        v.stepPingLock = static_cast<double>(pingLock);

        lastPlayedMidiNote = note;
        hasLastNote = true;

        // 303/SBS Wow-Capacitor Accent Surge accumulates on accented hits & high velocity (> 0.88).
        const bool trigAccent = accent || vel >= 0.90;
        if (trigAccent) {
            v.accentCap = std::min(1.5, v.accentCap * 0.55 + 1.0);
        }

        if (!doLegato) {
            v.ampEnv.trigger();
            v.modEnv.trigger();
            v.pitchPunchEnv = 1.0;
            v.noiseBurstEnv = 1.0;
            const double strikeEnergy =
                (0.35 + 0.65 * vel) + (trigAccent ? 0.35 : 0.0) + static_cast<double>(pingLock) * 0.45;
            if (voiceMode == VoiceMode::para) {
                paraLpgL.triggerStrike(strikeEnergy);
                paraLpgR.triggerStrike(strikeEnergy);
            } else {
                v.lpgL.triggerStrike(strikeEnergy);
                v.lpgR.triggerStrike(strikeEnergy);
            }
            retrigSec = 0.0;
            laneClock.notePpq = 0.0;
            ++laneClock.seed;
        } else if (pingLock > 0.05f || trigAccent) {
            const double strikeEnergy = 0.35 * (trigAccent ? 1.0 : 0.0) + static_cast<double>(pingLock) * 0.50;
            if (voiceMode == VoiceMode::para) {
                paraLpgL.triggerStrike(strikeEnergy);
                paraLpgR.triggerStrike(strikeEnergy);
            } else {
                v.lpgL.triggerStrike(strikeEnergy);
                v.lpgR.triggerStrike(strikeEnergy);
            }
        }
        return idx;
    }

    void voiceSlideTo(dsp::SeqKey key, int prevMember, int prevMidiNote, int midiNote, float velocity, bool accent,
                      float foldLock, float cutLock, float pingLock, double slideMs) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const double vel = std::clamp(static_cast<double>(velocity), 0.01, 1.0);
        const bool isMono = (voiceMode == VoiceMode::mono || voiceMode == VoiceMode::legato);
        int foundIdx = -1;
        if (isMono) {
            if (voices[0].active && voices[0].gate)
                foundIdx = 0;
        } else if (prevMidiNote >= 0) {
            std::uint64_t newestAge = 0;
            for (int i = 0; i < kMaxVoices; ++i) {
                const auto& cand = voices[static_cast<std::size_t>(i)];
                if (cand.active && cand.gate && cand.midiNote == prevMidiNote && cand.memberChannel == prevMember &&
                    cand.age >= newestAge) {
                    newestAge = cand.age;
                    foundIdx = i;
                }
            }
        }
        if (foundIdx < 0) {
            // No active voice to slide from: trigger cleanly with full envelopes!
            const auto idx =
                voiceNoteOn(note, velocity, key.member, accent, false, foldLock, cutLock, pingLock, slideMs);
            voices[idx].sourceNote = key.note;
            return;
        }
        Voice& v = voices[static_cast<std::size_t>(foundIdx)];
        v.midiNote = note;
        v.memberChannel = key.member;
        v.sourceNote = key.note;
        v.age = ++noteAgeCounter;
        v.velocity = vel;
        v.targetNotePitch = static_cast<double>(note);
        v.slideRateMs = slideMs;
        v.stepFoldLock = static_cast<double>(foldLock);
        v.stepCutLock = static_cast<double>(cutLock);
        v.stepPingLock = static_cast<double>(pingLock);
        lastPlayedMidiNote = note;
        hasLastNote = true;
        const bool trigAccent = accent || vel >= 0.90;
        if (trigAccent)
            v.accentCap = std::min(1.5, v.accentCap * 0.55 + 1.0);
        if (pingLock > 0.05f || trigAccent) {
            const double strikeEnergy = 0.35 * (trigAccent ? 1.0 : 0.0) + static_cast<double>(pingLock) * 0.50;
            if (voiceMode == VoiceMode::para) {
                paraLpgL.triggerStrike(strikeEnergy);
                paraLpgR.triggerStrike(strikeEnergy);
            } else {
                v.lpgL.triggerStrike(strikeEnergy);
                v.lpgR.triggerStrike(strikeEnergy);
            }
        }
    }

    void releaseVoice(Voice& v) noexcept HBA_NONBLOCKING {
        if (voiceMode == VoiceMode::para && v.gate)
            v.leaveSharedGate(paraLpgL);
        v.releaseFloorCap = v.ampEnv.value;
        v.gate = false;
        v.sustained = false;
        v.ampEnv.release();
        v.modEnv.release();
    }

    void setSustain(bool down, int member = 0) noexcept HBA_NONBLOCKING {
        if (!pedals.set(down, member))
            return;
        seq.releaseUnheld(pedals, hasLastParams && lastParams.on(ParamId::seqLatch));
        for (auto& v : voices) {
            if (v.active && v.sustained && !pedals.holds(v.memberChannel))
                voiceNoteOff(v.midiNote, v.memberChannel, false);
        }
    }

    void voiceNoteOff(int midiNote, int memberChannel, bool sustain,
                      bool allowMonoReturn = true) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = std::clamp(memberChannel, 0, 16);

        if (voiceMode == VoiceMode::mono || voiceMode == VoiceMode::legato) {
            // Also release any stray higher voices left over from a prior Poly/Para state.
            for (int i = 1; i < kMaxVoices; ++i) {
                auto& sv = voices[static_cast<std::size_t>(i)];
                if (sv.active && sv.gate && sv.midiNote == note && sv.memberChannel == ch)
                    releaseVoice(sv);
            }
            Voice& v = voices[0];
            if (!v.active || v.midiNote != note || v.memberChannel != ch)
                return;
            if (sustain) {
                v.sustained = true;
                return;
            }
            if (allowMonoReturn) {
                const auto next = memberNotes.top();
                if (next.note >= 0) {
                    v.midiNote = next.note;
                    v.sourceNote = next.note;
                    v.sustained = false;
                    v.memberChannel = next.channel;
                    v.velocity = std::clamp(static_cast<double>(next.velocity), 0.01, 1.0);
                    v.targetNotePitch = static_cast<double>(next.note);
                    v.slideRateMs = -1.0;
                    if (voiceMode == VoiceMode::mono) {
                        v.ampEnv.trigger();
                        v.modEnv.trigger();
                        v.lpgL.triggerStrike(0.35 + 0.65 * v.velocity);
                        v.lpgR.triggerStrike(0.35 + 0.65 * v.velocity);
                    }
                    return;
                }
            }
            releaseVoice(v);
            return;
        }

        for (auto& v : voices) {
            if (v.active && v.gate && v.midiNote == note && v.memberChannel == ch) {
                if (sustain) {
                    v.sustained = true;
                } else {
                    releaseVoice(v);
                }
            }
        }
    }

    void handleNoteOn(int midiNote, float velocity, int memberChannel,
                      const Params* paramsOpt) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const float vel = std::clamp(velocity, 0.01f, 1.0f);
        const int ch = std::clamp(memberChannel, 0, 16);
        const bool latch = paramsOpt ? paramsOpt->on(ParamId::seqLatch) : false;
        if (ch > 0)
            notePressure.set(note, 0.0f, ch);
        seq.keyDown(note, vel, latch, ch);

        const SeqMode sm = paramsOpt ? static_cast<SeqMode>(paramsOpt->choice(ParamId::seqMode)) : SeqMode::off;
        if (sm == SeqMode::off) {
            memberNotes.push(note, ch, vel);
            voiceNoteOn(note, vel, ch);
        }
    }

    void handleNoteOff(int midiNote, int memberChannel, const Params* paramsOpt) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = std::clamp(memberChannel, 0, 16);
        memberNotes.release(note, ch);
        const bool latch = paramsOpt ? paramsOpt->on(ParamId::seqLatch) : false;
        seq.keyUp(note, latch, ch, pedals);

        const SeqMode sm = paramsOpt ? static_cast<SeqMode>(paramsOpt->choice(ParamId::seqMode)) : SeqMode::off;
        if (sm == SeqMode::off) {
            voiceNoteOff(note, ch, pedals.holds(ch), true);
        }
    }

    static constexpr double kIdleVelocity = 0.8;

    // The sources that need no voice: the last key, the wheels and the macros.
    void setPlayedSources(ModSourceValues& sources, const Params& params,
                          const Expression& expression) const noexcept HBA_NONBLOCKING {
        const auto set = [&sources](ModSource source, double value, double low) noexcept HBA_NONBLOCKING {
            sources[static_cast<std::size_t>(source)] = std::clamp(value, low, 1.0);
        };
        set(ModSource::key, (static_cast<double>(lastPlayedMidiNote) - 60.0) / 48.0, -1.0);
        set(ModSource::bend, static_cast<double>(expression.pitchBend), -1.0);
        set(ModSource::wheel, static_cast<double>(expression.modWheel), 0.0);
        set(ModSource::slide, static_cast<double>(expression.slide), -1.0);
        set(ModSource::pressure, static_cast<double>(expression.pressure), 0.0);
        for (int m = 0; m < kMacroCount; ++m)
            sources[static_cast<std::size_t>(macroSource(m))] = static_cast<double>(params[macroParam(m)]);
    }

    // Track last seen params so noteOn/noteOff outside process() knows seqMode & seqLatch.
    Params lastParams{};
    bool hasLastParams = false;

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept HBA_NONBLOCKING {
        if (numSamples <= 0 || !outL || !outR)
            return;

        hba::dsp::ScopedFlushDenormals noDenormals;

        // Synchronize sequencer/voice mode transitions & oversampling cleanly.
        syncParams(params);
        const int qChoice = params.choice(ParamId::quality);
        const int ov = osOverride.load(std::memory_order_relaxed);
        const int desiredOs = (ov == 1 || ov == 2 || ov == 4) ? ov : kQualityFactors[static_cast<std::size_t>(qChoice)];
        setOsFactor(desiredOs);

        // Handle sustain pedal release (also updated immediately on MIDI CC64 via setSustain()).
        setSustain(expression.sustain);

        // Handle manual Vactrol PING button trigger!
        if (const float pVal = pendingPing.exchange(0.0f, std::memory_order_acq_rel); pVal > 0.001f) {
            const double pStrength = static_cast<double>(pVal);
            bool anyActive = false;
            for (auto& v : voices) {
                if (v.active) {
                    v.lpgL.triggerStrike(pStrength);
                    v.lpgR.triggerStrike(pStrength);
                    v.noiseBurstEnv = std::max(v.noiseBurstEnv, pStrength * 0.6);
                    anyActive = true;
                }
            }
            if (anyActive && voiceMode == VoiceMode::para) {
                paraLpgL.triggerStrike(pStrength);
                paraLpgR.triggerStrike(pStrength);
            }
            if (!anyActive) {
                // Audition a crisp West Coast ping on last played note (or C3) when idle!
                const std::size_t pingIdx = voiceNoteOn(
                    hasLastNote ? lastPlayedMidiNote : 48, static_cast<float>(std::clamp(pStrength, 0.3, 1.0)),
                    hba::dsp::MemberNotes::kAudition, true, false, 0.0f, 0.0f, 0.65f);
                voices[pingIdx].ampEnv.value = 1.0;
                voices[pingIdx].modEnv.value = 1.0;
                releaseVoice(voices[pingIdx]);
            }
        }

        const double bpm = std::clamp(transport.bpm > 1.0 ? transport.bpm : 120.0, kMinBpm, kMaxBpm);
        lastBpm.store(bpm, std::memory_order_relaxed);
        const double bendStRange = kBendSemitones[static_cast<std::size_t>(params.choice(ParamId::bendRange))];
        const double masterBendSt = expression.hasMasterBendSt
                                        ? static_cast<double>(expression.masterBendSt)
                                        : static_cast<double>(expression.pitchBend) * bendStRange;
        const double octaveSt = static_cast<double>(params.choice(ParamId::octave) - 2) * 12.0;

        float blockPeakL = 0.0f;
        float blockPeakR = 0.0f;

        int offset = 0;
        while (offset < numSamples) {
            const int chunk = std::min(kControlBlock, numSamples - offset);

            // 1. Advance Polymetric Sequencer / Arpeggiator
            dsp::SeqEventQueue seqEvents{};
            const double chunkPpq =
                transport.playing ? (transport.ppq + (static_cast<double>(offset) / sampleRate) * (bpm / 60.0)) : 0.0;
            if (!hasGlobalSums) {
                // The sequencer plays by the last chunk's modulation, and here there was none.
                auto sources = lastGlobalSources;
                sources[static_cast<std::size_t>(ModSource::vel)] = kIdleVelocity;
                setPlayedSources(sources, params, expression);
                auto clock = laneClock;
                clock.hostPpq = transport.playing ? chunkPpq : internalBeatPos;
                hba::core::runModulators<MotionTraits>(params, routes, curves, clock, sources);
                lastGlobalSums = Matrix::sums(routes, sources);
                hasGlobalSums = true;
            }
            const Params seqParams = Matrix::apply(params, lastGlobalSums);
            seq.advance(chunk, sampleRate, bpm, transport.playing, chunkPpq, transport.blockSeconds, seqParams,
                        sequence, seqEvents);
            const double slideMs = static_cast<double>(seqParams[ParamId::seqSlideTime]);
            for (int e = 0; e < seqEvents.count; ++e) {
                const auto& ev = seqEvents.items[static_cast<std::size_t>(e)];
                if (ev.kind == dsp::SeqEvent::Kind::noteOn) {
                    const auto idx = voiceNoteOn(ev.midiNote, ev.velocity, ev.key.member, ev.accent, false, ev.foldLock,
                                                 ev.cutoffLock, ev.pingLock, -1.0);
                    voices[idx].sourceNote = ev.key.note;
                } else if (ev.kind == dsp::SeqEvent::Kind::slideTo) {
                    voiceSlideTo(ev.key, ev.prevMember, ev.prevMidiNote, ev.midiNote, ev.velocity, ev.accent,
                                 ev.foldLock, ev.cutoffLock, ev.pingLock, slideMs);
                } else if (ev.kind == dsp::SeqEvent::Kind::noteOff) {
                    voiceNoteOff(ev.midiNote, ev.key.member, false, false);
                }
            }

            // 2. Advance shared Motion clocks & compute global Motion modulators
            const double chunkSec = static_cast<double>(chunk) / sampleRate;
            const double chunkBeats = chunkSec * (bpm / 60.0);
            freePhaseSec += chunkSec;
            retrigSec += chunkSec;
            if (transport.playing)
                internalBeatPos = chunkPpq;
            else
                internalBeatPos += chunkBeats;

            bool anyVoiceGated = false;
            double maxAmpEnv = 0.0;
            double maxModEnv = 0.0;
            double maxVacG = 0.0;
            double maxVacFast = 0.0;
            double maxVacSlow = 0.0;
            double maxAccent = 0.0;
            double newestVel = kIdleVelocity;
            std::uint64_t newestAge = 0;
            int leadVoiceIdx = -1;
            for (int vi = 0; vi < kMaxVoices; ++vi) {
                const auto& v = voices[static_cast<std::size_t>(vi)];
                if (!v.active)
                    continue;
                if (v.gate)
                    anyVoiceGated = true;
                maxAmpEnv = std::max(maxAmpEnv, v.ampEnv.value);
                maxModEnv = std::max(maxModEnv, v.modEnv.value);
                maxVacG = std::max(maxVacG, v.lpgL.conductance);
                maxVacFast = std::max(maxVacFast, v.lpgL.vFast);
                maxVacSlow = std::max(maxVacSlow, v.lpgL.vSlow);
                maxAccent = std::max(maxAccent, v.accentCap);
                if (v.age >= newestAge) {
                    newestAge = v.age;
                    newestVel = v.playedVelocity;
                    leadVoiceIdx = vi;
                }
            }
            if (voiceMode == VoiceMode::para) {
                maxVacG = std::max(maxVacG, paraLpgL.conductance);
                maxVacFast = std::max(maxVacFast, paraLpgL.vFast);
                maxVacSlow = std::max(maxVacSlow, paraLpgL.vSlow);
                newestVel = newestVoice().playedVelocity;
            }

            laneClock.hostPpq = internalBeatPos;
            laneClock.notePpq += chunkBeats;
            laneClock.freeSec = freePhaseSec;
            laneClock.noteSec = retrigSec;
            if (anyVoiceGated) {
                laneClock.releasePpq = -1.0;
            } else if (laneClock.releasePpq < 0.0) {
                laneClock.releasePpq = laneClock.notePpq;
            }

            ModSourceValues globalSrc = lastGlobalSources;
            globalSrc[static_cast<std::size_t>(ModSource::off)] = 0.0;
            globalSrc[static_cast<std::size_t>(ModSource::vactrol)] = std::clamp(maxVacG, 0.0, 1.0);
            globalSrc[static_cast<std::size_t>(ModSource::seqFold)] = static_cast<double>(seq.liveFoldLock);
            globalSrc[static_cast<std::size_t>(ModSource::seqCut)] = static_cast<double>(seq.liveCutoffLock);
            globalSrc[static_cast<std::size_t>(ModSource::seqAcc)] =
                std::clamp(std::max(static_cast<double>(seq.liveAccent), maxAccent * 0.7), 0.0, 1.0);
            globalSrc[static_cast<std::size_t>(ModSource::modEnv)] = maxModEnv;
            globalSrc[static_cast<std::size_t>(ModSource::ampEnv)] = maxAmpEnv;
            globalSrc[static_cast<std::size_t>(ModSource::vel)] = newestVel;
            globalSrc[static_cast<std::size_t>(ModSource::voiceRnd)] = 0.0;
            setPlayedSources(globalSrc, params, expression);

            double liveMotion = 1.0;
            const auto liveModCfg = hba::core::runModulators<MotionTraits>(params, routes, curves, laneClock, globalSrc,
                                                                           liveMotion, &modPlayback);
            lastGlobalSources = globalSrc;

            ModSends globalSends{};
            const auto globalSums = Matrix::sums(routes, globalSrc, globalSends);
            const Params globalMod = Matrix::apply(params, globalSums);
            lastGlobalSums = globalSums;

            // Voice synthesis buffers for this chunk (fixed stack arrays, zero allocations)
            std::array<float, kControlBlock * 4> osMixL{};
            std::array<float, kControlBlock * 4> osMixR{};
            std::array<float, kControlBlock * 4> osSubMix{};
            // Para: the notes let go, each already through its own gate; and every note before the gate.
            std::array<float, kControlBlock * 4> osOwnL{};
            std::array<float, kControlBlock * 4> osOwnR{};
            std::array<float, kControlBlock * 4> osOwnSub{};
            std::array<float, kControlBlock * 4> osDryL{};
            std::array<float, kControlBlock * 4> osDryR{};
            std::array<double, kControlBlock> paraMaxAmp{};
            std::array<double, kControlBlock> paraMaxMod{};
            std::array<double, kControlBlock> paraMaxAcc{};
            std::array<double, kControlBlock> paraLeadPitch{};
            std::array<double, kControlBlock> mixL{};
            std::array<double, kControlBlock> mixR{};
            bool paraHasVoice = false;
            const Voice& paraLead = newestVoice();
            for (auto& pitch : paraLeadPitch)
                pitch = paraLead.currentNotePitch;

            const double osFs = sampleRate * static_cast<double>(activeOs);
            const double noiseDraws = kNoiseHz / osFs;
            const int uniCount = kUnisonCounts[static_cast<std::size_t>(params.choice(ParamId::unisonVoices))];
            const int uniIdx = params.choice(ParamId::unisonVoices);
            const double uniGain = 1.0 / std::sqrt(static_cast<double>(uniCount));
            const bool ratioLock = params.on(ParamId::modRatioLock);
            const double subDiv = params.choice(ParamId::subOctave) == 0 ? 0.5 : 0.25;
            const auto oscShape = static_cast<OscShape>(params.choice(ParamId::oscShape));
            const auto xmodMode = static_cast<XModMode>(params.choice(ParamId::xmodMode));
            const auto foldModel = static_cast<FoldModel>(params.choice(ParamId::foldModel));
            const auto lpgMode = static_cast<LpgMode>(params.choice(ParamId::lpgMode));
            const auto circuitRoute = static_cast<CircuitRoute>(params.choice(ParamId::circuitRoute));
            const auto acidModel = static_cast<AcidModel>(params.choice(ParamId::acidModel));

            double chunkFoldEnergy = 0.0;
            double leadFoldAmt = static_cast<double>(globalMod[ParamId::foldAmount]);
            double leadFoldSym = static_cast<double>(globalMod[ParamId::foldSym]);
            double leadFmIdx = static_cast<double>(globalMod[ParamId::fmIndex]);
            double leadLpgHz = static_cast<double>(globalMod[ParamId::lpgCutoff]);
            double leadLpgRes = static_cast<double>(globalMod[ParamId::lpgRes]);
            double leadAcidHz = static_cast<double>(globalMod[ParamId::acidCutoff]);
            double leadAcidRes = static_cast<double>(globalMod[ParamId::acidRes]);
            double leadNoteHz = 261.63;

            const bool isPara = (voiceMode == VoiceMode::para);
            const double paraStrike = static_cast<double>(globalMod[ParamId::lpgStrike]);
            const double paraDecayMs = static_cast<double>(globalMod[ParamId::lpgDecay]);
            const double paraDamp = static_cast<double>(globalMod[ParamId::lpgDamp]);
            const double paraEnvAmt = static_cast<double>(globalMod[ParamId::lpgEnvAmt]);
            const double paraAccentAmt = static_cast<double>(globalMod[ParamId::acidAccent]);
            const double paraVelToLpg = static_cast<double>(globalMod[ParamId::velToLpg]);
            const double paraVelToAcid = static_cast<double>(globalMod[ParamId::velToAcid]);
            paraBaseHz = static_cast<double>(globalMod[ParamId::lpgCutoff]);

            // 3. Per-voice DSP
            for (int vi = 0; vi < kMaxVoices; ++vi) {
                Voice& v = voices[static_cast<std::size_t>(vi)];
                if (!v.active)
                    continue;

                // Per-voice modulation source vector
                ModSourceValues vSrc = globalSrc;
                const int mCh = std::clamp(v.memberChannel, 0, 16);
                const double mBendSt = static_cast<double>(chanBendSt[static_cast<std::size_t>(mCh)]);
                const double mSlide = std::clamp(static_cast<double>(expression.slide) +
                                                     static_cast<double>(chanSlide[static_cast<std::size_t>(mCh)]),
                                                 -1.0, 1.0);
                const double mPres =
                    std::clamp(std::max(static_cast<double>(expression.pressure),
                                        std::max(static_cast<double>(chanPressure[static_cast<std::size_t>(mCh)]),
                                                 static_cast<double>(notePressure.get(v.sourceNote, mCh)))),
                               0.0, 1.0);

                vSrc[static_cast<std::size_t>(ModSource::vactrol)] = isPara ? paraConductance(v) : v.lpgL.conductance;
                vSrc[static_cast<std::size_t>(ModSource::seqFold)] = v.stepFoldLock;
                vSrc[static_cast<std::size_t>(ModSource::seqCut)] = v.stepCutLock;
                vSrc[static_cast<std::size_t>(ModSource::seqAcc)] = std::clamp(v.accentCap, 0.0, 1.0);
                vSrc[static_cast<std::size_t>(ModSource::modEnv)] = v.modEnv.value;
                vSrc[static_cast<std::size_t>(ModSource::ampEnv)] = v.ampEnv.value;
                vSrc[static_cast<std::size_t>(ModSource::key)] =
                    std::clamp((v.currentNotePitch - 60.0) / 48.0, -1.0, 1.0);
                vSrc[static_cast<std::size_t>(ModSource::vel)] = v.playedVelocity;
                vSrc[static_cast<std::size_t>(ModSource::bend)] =
                    std::clamp(static_cast<double>(expression.pitchBend) +
                                   mBendSt / std::max(1.0, static_cast<double>(memberBendRange)),
                               -1.0, 1.0);
                vSrc[static_cast<std::size_t>(ModSource::slide)] = mSlide;
                vSrc[static_cast<std::size_t>(ModSource::pressure)] = mPres;
                vSrc[static_cast<std::size_t>(ModSource::voiceRnd)] = v.voiceRnd;

                const auto vSums = Matrix::sums(routes, vSrc);
                const Params vp = Matrix::apply(params, vSums);

                const AdsrCoefs ampCoefs = makeAdsrCoefs(sampleRate, vp[ParamId::ampAttack], vp[ParamId::ampDecay],
                                                         vp[ParamId::ampSustain], vp[ParamId::ampRelease]);
                const AdsrCoefs modCoefs = makeAdsrCoefs(sampleRate, vp[ParamId::modAttack], vp[ParamId::modDecay],
                                                         vp[ParamId::modSustain], vp[ParamId::modRelease]);

                const double activeGlideMs =
                    (v.slideRateMs >= 0.0) ? v.slideRateMs : static_cast<double>(vp[ParamId::glideMs]);
                const double glideAlpha =
                    (activeGlideMs <= 0.1) ? 1.0 : (1.0 - std::exp(-1.0 / (activeGlideMs * 0.001 * sampleRate)));
                // Snappy 7.5 ms analog drum-head transient decay (decays cleanly within ~22 ms — zero Atari laser
                // tail!).
                const double punchDecay = std::exp(-1.0 / (0.0075 * sampleRate));
                const double accentDecay = std::exp(-1.0 / (0.140 * sampleRate));
                const double gainSlipDecay = std::exp(-1.0 / (0.002 * sampleRate));
                const double velocityCoef = 1.0 - std::exp(-1.0 / (0.003 * sampleRate));
                const double noiseBurstDecay = std::exp(-1.0 / (0.024 * sampleRate));
                // Subtle per-voice discrete analog thermal pitch & filter tolerance (organic hardware warmth on
                // chords).
                const double analogDriftSt =
                    0.015 * std::sin(freePhaseSec * (0.43 + 0.17 * static_cast<double>(vi)) + v.voiceRnd * 3.14) +
                    0.012 * v.voiceRnd;
                const double analogFilterSpread = 1.0 + 0.018 * v.voiceRnd;

                // Effective per-voice parameters (combining matrix + per-step sequencer locks!)
                const double oscSym = static_cast<double>(vp[ParamId::oscSym]);
                const double modRatioSt = static_cast<double>(vp[ParamId::modRatio]);
                const double modFine = static_cast<double>(vp[ParamId::modFine]);
                const double modMult = modFreqMultiplier(modRatioSt, modFine, ratioLock);
                const double fmIndex = static_cast<double>(vp[ParamId::fmIndex]);
                const double fbAmount = static_cast<double>(vp[ParamId::fbAmount]);
                const double modLevel = static_cast<double>(vp[ParamId::modLevel]);
                const double subLevel = static_cast<double>(vp[ParamId::subLevel]);
                const double detuneAmt = static_cast<double>(vp[ParamId::unisonDetune]);

                const double foldAmt =
                    std::clamp(static_cast<double>(vp[ParamId::foldAmount]) + v.stepFoldLock * 0.65, 0.0, 1.0);
                const double foldSym = static_cast<double>(vp[ParamId::foldSym]);
                const double foldTone = static_cast<double>(vp[ParamId::foldTone]);
                const double foldMix = static_cast<double>(vp[ParamId::foldMix]);
                const double overdrive = static_cast<double>(vp[ParamId::overdrive]);
                const double noiseLevel = static_cast<double>(vp[ParamId::noiseLevel]);

                const double velToLpg = static_cast<double>(vp[ParamId::velToLpg]);
                const double velToAcid = static_cast<double>(vp[ParamId::velToAcid]);
                const double lpgBaseHz = static_cast<double>(vp[ParamId::lpgCutoff]);
                const double lpgStrike =
                    static_cast<double>(vp[ParamId::lpgStrike]) * (1.0 - velToLpg + velToLpg * v.playedVelocity);
                const double lpgDecayMs = static_cast<double>(vp[ParamId::lpgDecay]);
                const double lpgRes = static_cast<double>(vp[ParamId::lpgRes]);
                const double lpgDamp = static_cast<double>(vp[ParamId::lpgDamp]);
                const double lpgEnvAmt = static_cast<double>(vp[ParamId::lpgEnvAmt]);

                const double acidBaseHz = static_cast<double>(vp[ParamId::acidCutoff]);
                const double acidResBase = static_cast<double>(vp[ParamId::acidRes]);
                const double acidEnvAmt = static_cast<double>(vp[ParamId::acidEnvAmt]);
                const double acidAccentAmt = static_cast<double>(vp[ParamId::acidAccent]);
                const double acidDrive = static_cast<double>(vp[ParamId::acidDrive]);
                const double acidKeytrack = static_cast<double>(vp[ParamId::acidKeytrack]);
                const double acidMix = static_cast<double>(vp[ParamId::acidMix]);
                const double pitchPunchSt = static_cast<double>(vp[ParamId::pitchPunch]);

                if (uniCount > 1 && v.lastUniCount == 1)
                    v.folderR.reset();
                v.lastUniCount = uniCount;

                for (int n = 0; n < chunk; ++n) {
                    v.currentNotePitch += glideAlpha * (v.targetNotePitch - v.currentNotePitch);
                    v.playedVelocity += velocityCoef * (v.velocity - v.playedVelocity);
                    const double velAmpScale = 0.45 + 0.55 * v.playedVelocity;
                    v.pitchPunchEnv *= punchDecay;
                    v.accentCap *= accentDecay;
                    v.noiseBurstEnv *= noiseBurstDecay;

                    const double aEnv = v.ampEnv.tick(ampCoefs);
                    const double mEnv = v.modEnv.tick(modCoefs);

                    const double punchCurved = v.pitchPunchEnv * v.pitchPunchEnv;
                    const double notePitch = v.currentNotePitch + octaveSt + masterBendSt + mBendSt +
                                             pitchPunchSt * punchCurved + analogDriftSt;
                    const double baseHz = std::clamp(hba::dsp::midiToHz(notePitch), 16.0, 14000.0);

                    if (isPara) {
                        const auto ni = static_cast<std::size_t>(n);
                        paraMaxAmp[ni] = std::max(paraMaxAmp[ni], aEnv);
                        paraMaxMod[ni] = std::max(paraMaxMod[ni], mEnv);
                        paraMaxAcc[ni] = std::max(paraMaxAcc[ni], v.accentCap);
                        if (&v == &paraLead)
                            paraLeadPitch[ni] = v.currentNotePitch;
                    }

                    // Compute Acid cutoff with keytrack, CV envelope sweep, step lock & accent surge.
                    // Clamp consistently to audible ceiling (never osFs*0.44 = 42 kHz) so 1x/2x/4x Quality match
                    // identically!
                    const double ktOct = acidKeytrack * ((v.currentNotePitch - 60.0) / 12.0);
                    const double envOct = acidEnvAmt * 5.0 * law::acidCvCurve(mEnv) *
                                          (1.0 - velToAcid * 0.45 + velToAcid * 0.45 * v.playedVelocity);
                    const double accOct = acidAccentAmt * 2.5 * v.accentCap;
                    const double lockOct = v.stepCutLock * 3.6;
                    const double maxAcidHz = std::min(18000.0, sampleRate * 0.42);
                    const double effAcidHz =
                        std::clamp(acidBaseHz * analogFilterSpread * std::exp2(ktOct + envOct + accOct + lockOct), 20.0,
                                   maxAcidHz);
                    const double effAcidRes = std::clamp(acidResBase + acidAccentAmt * 0.22 * v.accentCap, 0.0, 1.0);
                    const double effAcidDrive = std::clamp(acidDrive + acidAccentAmt * 0.25 * v.accentCap, 0.0, 1.0);

                    // Advance CdS Vactrol cell at base rate (for smooth, oversampling-invariant physical decay!)
                    double vactrolG = 0.0;
                    if (!isPara) {
                        vactrolG = v.lpgL.tickCell(sampleRate, lpgMode, lpgStrike, lpgDecayMs, lpgDamp, lpgEnvAmt, mEnv,
                                                   aEnv, v.accentCap * acidAccentAmt);
                        v.lpgR.conductance = vactrolG;
                        v.lpgR.vFast = v.lpgL.vFast;
                        v.lpgR.vSlow = v.lpgL.vSlow;
                    } else if (v.ownGate > 0.0) {
                        vactrolG = v.lpgL.tickCell(
                            sampleRate, lpgMode, paraStrike * (1.0 - paraVelToLpg + paraVelToLpg * v.playedVelocity),
                            paraDecayMs, paraDamp, paraEnvAmt, mEnv, aEnv, v.accentCap * paraAccentAmt);
                        // Struck again before it had gone: back onto the shared gate, without a jump.
                        if (v.gate)
                            v.ownGate = std::max(0.0, v.ownGate - 1.0 / (0.002 * sampleRate));
                    }
                    const double tailFloor = std::min(v.releaseFloorCap, vactrolG * 0.45);
                    const auto envGain = [&](double conductance, double floor) noexcept HBA_NONBLOCKING {
                        if (lpgMode == LpgMode::ping)
                            return std::max(aEnv, std::min(1.0, conductance * 1.35));
                        return lpgMode == LpgMode::lp ? aEnv : std::max(aEnv, floor);
                    };
                    // A key struck again carries on from the level it had faded to: its own, or the vactrol's
                    // afterglow.
                    const double struckGain = envGain(vactrolG, v.gate ? 0.0 : tailFloor) * velAmpScale * 0.60;
                    if (v.struckAgain) {
                        v.gainSlip = v.lastGain - struckGain;
                        v.struckAgain = false;
                    }
                    const double polyGain = struckGain + v.gainSlip;
                    v.lastGain = polyGain;
                    v.gainSlip *= gainSlipDecay;
                    double heldGain = 0.0;
                    double ownGain = 0.0;
                    double ownVca = 0.0;
                    if (isPara) {
                        const double paraScale = velAmpScale * 0.54;
                        heldGain = (1.0 - v.ownGate) * envGain(paraLpgL.conductance, 0.0) * paraScale;
                        if (v.ownGate > 0.0) {
                            ownGain = v.ownGate * envGain(vactrolG, tailFloor) * paraScale;
                            ownVca = law::vactrolVcaGain(lpgMode, paraBaseHz, vactrolG);
                        }
                    }

                    // Oversampled synthesis inner loop (1x / 2x / 4x)
                    const int baseOsIdx = n * activeOs;
                    const double dtSub = std::clamp((baseHz * subDiv) / osFs, 1.0e-6, 0.42);
                    for (int os = 0; os < activeOs; ++os) {
                        double oscL = 0.0;
                        double oscR = 0.0;
                        double crossBiasSum = 0.0;

                        for (int u = 0; u < uniCount; ++u) {
                            const double detCents =
                                kUnisonDetuneTable[static_cast<std::size_t>(uniIdx)][static_cast<std::size_t>(u)] *
                                detuneAmt * 38.0;
                            const double layerHz = baseHz * std::exp2(detCents / 1200.0);
                            const double layerModHz = std::clamp(layerHz * modMult, 4.0, osFs * 0.43);
                            const auto res = v.osc[static_cast<std::size_t>(u)].tick(
                                layerHz, layerModHz, osFs, oscShape, xmodMode, oscSym, fmIndex, fbAmount, modLevel);
                            const double pan =
                                kUnisonPanTable[static_cast<std::size_t>(uniIdx)][static_cast<std::size_t>(u)] *
                                (0.35 + 0.65 * detuneAmt);
                            const double gL = std::sqrt(0.5 * (1.0 - pan)) * uniGain;
                            const double gR = std::sqrt(0.5 * (1.0 + pan)) * uniGain;
                            oscL += res.mainSig * gL;
                            oscR += res.mainSig * gR;
                            crossBiasSum += res.crossFoldBias * uniGain;
                        }

                        // Dedicated pitch-locked sub oscillator (never detuned or boosted by unison).
                        v.subPhase += dtSub;
                        if (v.subPhase >= 1.0)
                            v.subPhase -= std::floor(v.subPhase);
                        const double subWave =
                            std::sin(dsp::kTwoPi * v.subPhase) * 0.92 + std::sin(2.0 * dsp::kTwoPi * v.subPhase) * 0.08;

                        if (noiseLevel > 1.0e-4) {
                            const double nz = v.nextNoise(noiseDraws) * noiseLevel * (0.28 + 0.72 * v.noiseBurstEnv);
                            oscL += nz;
                            oscR += nz * 0.85;
                        }

                        // ADAA2 Wavefolder + Cubic Overdrive
                        const double fL = v.folderL.process(oscL, foldModel, foldAmt, foldSym, foldTone, foldMix,
                                                            overdrive, crossBiasSum, osFs);
                        const double fR = (uniCount > 1)
                                              ? v.folderR.process(oscR, foldModel, foldAmt, foldSym, foldTone, foldMix,
                                                                  overdrive, crossBiasSum, osFs)
                                              : fL;
                        if (os == 0)
                            v.lastFoldSample = 0.5 * (fL + fR);

                        const double subAudio = subWave * subLevel * 0.72;
                        const auto osSlot = static_cast<std::size_t>(baseOsIdx + os);
                        if (isPara) {
                            const bool split = circuitRoute == CircuitRoute::splitSub;
                            const double sL = split ? fL : fL + subAudio;
                            const double sR = split ? fR : fR + subAudio;
                            const double sub = split ? subAudio : 0.0;
                            osMixL[osSlot] += static_cast<float>(sL * heldGain);
                            osMixR[osSlot] += static_cast<float>(sR * heldGain);
                            osSubMix[osSlot] += static_cast<float>(sub * heldGain);
                            osOwnL[osSlot] += static_cast<float>(sL * ownGain * ownVca);
                            osOwnR[osSlot] += static_cast<float>(sR * ownGain * ownVca);
                            osOwnSub[osSlot] += static_cast<float>(sub * ownGain * ownVca);
                            v.lastOutL = sL * (heldGain + ownGain);
                            v.lastOutR = sR * (heldGain + ownGain);
                            v.lastSub = sub * (heldGain + ownGain);
                            osDryL[osSlot] += static_cast<float>(v.lastOutL);
                            osDryR[osSlot] += static_cast<float>(v.lastOutR);
                            paraHasVoice = true;
                        } else {
                            // Full Poly/Mono/Legato circuit routing: LPG <-> Acid + Sub
                            double sigL = fL;
                            double sigR = fR;
                            if (circuitRoute != CircuitRoute::splitSub) {
                                sigL += subAudio;
                                sigR += subAudio;
                            }

                            double outVoiceL = 0.0;
                            double outVoiceR = 0.0;
                            switch (circuitRoute) {
                            case CircuitRoute::lpgToAcid: {
                                const double l1 = v.lpgL.processAudio(sigL, lpgMode, lpgBaseHz, lpgRes, vactrolG, osFs);
                                const double r1 = v.lpgR.processAudio(sigR, lpgMode, lpgBaseHz, lpgRes, vactrolG, osFs);
                                const double aL =
                                    v.acidL.process(l1, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                                const double aR =
                                    v.acidR.process(r1, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                                outVoiceL = l1 * (1.0 - acidMix) + aL * acidMix;
                                outVoiceR = r1 * (1.0 - acidMix) + aR * acidMix;
                                break;
                            }
                            case CircuitRoute::acidToLpg: {
                                const double aL =
                                    v.acidL.process(sigL, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                                const double aR =
                                    v.acidR.process(sigR, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                                const double mL = sigL * (1.0 - acidMix) + aL * acidMix;
                                const double mR = sigR * (1.0 - acidMix) + aR * acidMix;
                                outVoiceL = v.lpgL.processAudio(mL, lpgMode, lpgBaseHz, lpgRes, vactrolG, osFs);
                                outVoiceR = v.lpgR.processAudio(mR, lpgMode, lpgBaseHz, lpgRes, vactrolG, osFs);
                                break;
                            }
                            case CircuitRoute::parallel: {
                                const double l1 = v.lpgL.processAudio(sigL, lpgMode, lpgBaseHz, lpgRes, vactrolG, osFs);
                                const double r1 = v.lpgR.processAudio(sigR, lpgMode, lpgBaseHz, lpgRes, vactrolG, osFs);
                                const double aL =
                                    v.acidL.process(sigL, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                                const double aR =
                                    v.acidR.process(sigR, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                                outVoiceL = 0.5 * l1 + 0.5 * (sigL * (1.0 - acidMix) + aL * acidMix);
                                outVoiceR = 0.5 * r1 + 0.5 * (sigR * (1.0 - acidMix) + aR * acidMix);
                                break;
                            }
                            case CircuitRoute::splitSub: {
                                const double l1 = v.lpgL.processAudio(sigL, lpgMode, lpgBaseHz, lpgRes, vactrolG, osFs);
                                const double r1 = v.lpgR.processAudio(sigR, lpgMode, lpgBaseHz, lpgRes, vactrolG, osFs);
                                const double aL =
                                    v.acidL.process(l1, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                                const double aR =
                                    v.acidR.process(r1, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                                const double subVca = law::vactrolVcaGain(lpgMode, lpgBaseHz, vactrolG);
                                outVoiceL = l1 * (1.0 - acidMix) + aL * acidMix + subAudio * subVca;
                                outVoiceR = r1 * (1.0 - acidMix) + aR * acidMix + subAudio * subVca;
                                break;
                            }
                            case CircuitRoute::count:
                                break;
                            }

                            const double vOutL = outVoiceL * polyGain;
                            const double vOutR = outVoiceR * polyGain;
                            v.lastOutL = vOutL;
                            v.lastOutR = vOutR;
                            osMixL[osSlot] += static_cast<float>(vOutL);
                            osMixR[osSlot] += static_cast<float>(vOutR);
                        }
                    }

                    if (vi == leadVoiceIdx) {
                        if (n == chunk - 1) {
                            leadFoldAmt = foldAmt;
                            leadFoldSym = foldSym;
                            leadFmIdx = fmIndex;
                            leadLpgHz = law::vactrolCutoffHz(lpgBaseHz, isPara ? paraConductance(v) : vactrolG);
                            leadLpgRes = lpgRes;
                            leadAcidHz = effAcidHz;
                            leadAcidRes = effAcidRes;
                            leadNoteHz = baseHz;
                        }
                        snap.foldWave[static_cast<std::size_t>(foldWritePos)] =
                            static_cast<float>(std::clamp(v.lastFoldSample, -1.5, 1.5));
                        foldWritePos = (foldWritePos + 1) % kTelemetryWavePts;
                    }
                    chunkFoldEnergy += std::abs(v.lastFoldSample);
                }

                // Voice retirement check (keep voice alive while Vactrol slow trap is still audibly glowing!)
                const bool gateOpen = v.lpgL.conductance >= 1.5e-3;
                const bool keepLpgTail = isPara ? gateOpen && lpgMode != LpgMode::lp &&
                                                      (lpgMode == LpgMode::ping || v.releaseFloorCap > 1.0e-4)
                                                : gateOpen;
                if (!v.gate && !v.ampEnv.active() && !keepLpgTail) {
                    v.active = false;
                    v.lastOutL = v.lastOutR = v.lastSub = 0.0;
                }
            }

            // Apply 4 ms voice-steal de-click fade: into the output, or in Para past the stolen voices' own gates
            if (stealFadeSamples > 0) {
                auto& fadeL = isPara ? osOwnL : osMixL;
                auto& fadeR = isPara ? osOwnR : osMixR;
                const int osTotal = std::min(chunk * activeOs, stealFadeSamples);
                for (int s = 0; s < osTotal; ++s, --stealFadeSamples) {
                    const auto slot = static_cast<std::size_t>(s);
                    const double g = static_cast<double>(stealFadeSamples) / static_cast<double>(stealFadeTotal);
                    fadeL[slot] += static_cast<float>(stealFadeL * g);
                    fadeR[slot] += static_cast<float>(stealFadeR * g);
                    osOwnSub[slot] += static_cast<float>(stealFadeSub * g);
                    osDryL[slot] += static_cast<float>(stealFadeDryL * g);
                    osDryR[slot] += static_cast<float>(stealFadeDryR * g);
                }
                if (stealFadeSamples == 0)
                    clearStealFade();
            }

            // Paraphonic shared oversampled Vactrol LPG & Acid Filter bus
            if (isPara && (paraHasVoice || paraLpgL.conductance > 1.0e-3 || paraAcidEnergy > 1.0e-12)) {
                const double lpgStrike = paraStrike * (1.0 - paraVelToLpg + paraVelToLpg * newestVel);
                const double lpgRes = static_cast<double>(globalMod[ParamId::lpgRes]);
                const double acidBaseHz = static_cast<double>(globalMod[ParamId::acidCutoff]);
                const double acidResBase = static_cast<double>(globalMod[ParamId::acidRes]);
                const double acidEnvAmt = static_cast<double>(globalMod[ParamId::acidEnvAmt]);
                const double acidDriveBase = static_cast<double>(globalMod[ParamId::acidDrive]);
                const double acidKeytrack = static_cast<double>(globalMod[ParamId::acidKeytrack]);
                const double acidMix = static_cast<double>(globalMod[ParamId::acidMix]);

                double chunkParaEnergy = 0.0;
                for (int n = 0; n < chunk; ++n) {
                    const auto ni = static_cast<std::size_t>(n);
                    const double pAmp = paraMaxAmp[ni];
                    const double pMod = paraMaxMod[ni];
                    const double pAcc = paraMaxAcc[ni];

                    const double gCds = paraLpgL.tickCell(sampleRate, lpgMode, lpgStrike, paraDecayMs, paraDamp,
                                                          paraEnvAmt, pMod, pAmp, pAcc * paraAccentAmt);
                    paraLpgR.conductance = gCds;
                    paraLpgR.vFast = paraLpgL.vFast;
                    paraLpgR.vSlow = paraLpgL.vSlow;

                    const double ktOct = acidKeytrack * ((paraLeadPitch[ni] - 60.0) / 12.0);
                    const double envOct = acidEnvAmt * 5.0 * law::acidCvCurve(pMod) *
                                          (1.0 - paraVelToAcid * 0.45 + paraVelToAcid * 0.45 * newestVel);
                    const double accOct = paraAccentAmt * 2.5 * pAcc;
                    const double lockOct = paraLead.stepCutLock * 3.6;
                    const double maxAcidHz = std::min(18000.0, sampleRate * 0.42);
                    const double effAcidHz =
                        std::clamp(acidBaseHz * std::exp2(ktOct + envOct + accOct + lockOct), 20.0, maxAcidHz);
                    const double effAcidRes = std::clamp(acidResBase + paraAccentAmt * 0.22 * pAcc, 0.0, 1.0);
                    const double effAcidDrive = std::clamp(acidDriveBase + paraAccentAmt * 0.25 * pAcc, 0.0, 1.0);
                    if (n == chunk - 1) {
                        leadLpgHz = law::vactrolCutoffHz(paraBaseHz, gCds);
                        leadLpgRes = lpgRes;
                        leadAcidHz = effAcidHz;
                        leadAcidRes = effAcidRes;
                    }

                    const double sharedVca = law::vactrolVcaGain(lpgMode, paraBaseHz, gCds);
                    const double undoShared = 1.0 / std::max(sharedVca, 1.0e-3);
                    const int baseOsIdx = n * activeOs;
                    for (int os = 0; os < activeOs; ++os) {
                        const auto osSlot = static_cast<std::size_t>(baseOsIdx + os);
                        const double sL = osMixL[osSlot] + undoShared * osOwnL[osSlot];
                        const double sR = osMixR[osSlot] + undoShared * osOwnR[osSlot];
                        const double subS = osSubMix[osSlot] + undoShared * osOwnSub[osSlot];

                        double outBusL = 0.0;
                        double outBusR = 0.0;
                        switch (circuitRoute) {
                        case CircuitRoute::lpgToAcid: {
                            const double l1 = paraLpgL.processAudio(sL, lpgMode, paraBaseHz, lpgRes, gCds, osFs);
                            const double r1 = paraLpgR.processAudio(sR, lpgMode, paraBaseHz, lpgRes, gCds, osFs);
                            const double aL =
                                paraAcidL.process(l1, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                            const double aR =
                                paraAcidR.process(r1, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                            outBusL = l1 * (1.0 - acidMix) + aL * acidMix;
                            outBusR = r1 * (1.0 - acidMix) + aR * acidMix;
                            break;
                        }
                        case CircuitRoute::acidToLpg: {
                            const double aL =
                                paraAcidL.process(sL, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                            const double aR =
                                paraAcidR.process(sR, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                            const double mL = sL * (1.0 - acidMix) + aL * acidMix;
                            const double mR = sR * (1.0 - acidMix) + aR * acidMix;
                            outBusL = paraLpgL.processAudio(mL, lpgMode, paraBaseHz, lpgRes, gCds, osFs);
                            outBusR = paraLpgR.processAudio(mR, lpgMode, paraBaseHz, lpgRes, gCds, osFs);
                            break;
                        }
                        case CircuitRoute::parallel: {
                            const double l1 = paraLpgL.processAudio(sL, lpgMode, paraBaseHz, lpgRes, gCds, osFs);
                            const double r1 = paraLpgR.processAudio(sR, lpgMode, paraBaseHz, lpgRes, gCds, osFs);
                            const double dL = osDryL[osSlot];
                            const double dR = osDryR[osSlot];
                            const double aL =
                                paraAcidL.process(dL, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                            const double aR =
                                paraAcidR.process(dR, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                            outBusL = 0.5 * l1 + 0.5 * (dL * (1.0 - acidMix) + aL * acidMix);
                            outBusR = 0.5 * r1 + 0.5 * (dR * (1.0 - acidMix) + aR * acidMix);
                            break;
                        }
                        case CircuitRoute::splitSub: {
                            const double l1 = paraLpgL.processAudio(sL, lpgMode, paraBaseHz, lpgRes, gCds, osFs);
                            const double r1 = paraLpgR.processAudio(sR, lpgMode, paraBaseHz, lpgRes, gCds, osFs);
                            const double aL =
                                paraAcidL.process(l1, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                            const double aR =
                                paraAcidR.process(r1, acidModel, effAcidHz, effAcidRes, effAcidDrive, osFs);
                            outBusL = l1 * (1.0 - acidMix) + aL * acidMix + subS * sharedVca;
                            outBusR = r1 * (1.0 - acidMix) + aR * acidMix + subS * sharedVca;
                            break;
                        }
                        case CircuitRoute::count:
                            break;
                        }

                        osMixL[osSlot] = static_cast<float>(outBusL);
                        osMixR[osSlot] = static_cast<float>(outBusR);
                        chunkParaEnergy = std::max(chunkParaEnergy, outBusL * outBusL + outBusR * outBusR);
                    }
                }
                paraAcidEnergy = chunkParaEnergy;
                if (!paraHasVoice && paraLpgL.conductance <= 1.0e-3 && paraAcidEnergy <= 1.0e-12) {
                    paraAcidL.reset();
                    paraAcidR.reset();
                    paraAcidEnergy = 0.0;
                }
            }

            // Decimate summed oversampled bus ONCE per block sample (12x faster & pure nonblocking!)
            for (int n = 0; n < chunk; ++n) {
                if (activeOs == 1) {
                    mixL[static_cast<std::size_t>(n)] = static_cast<double>(osMixL[static_cast<std::size_t>(n)]);
                    mixR[static_cast<std::size_t>(n)] = static_cast<double>(osMixR[static_cast<std::size_t>(n)]);
                } else if (activeOs == 2) {
                    mixL[static_cast<std::size_t>(n)] =
                        static_cast<double>(decim2L.process(&osMixL[static_cast<std::size_t>(n * 2)]));
                    mixR[static_cast<std::size_t>(n)] =
                        static_cast<double>(decim2R.process(&osMixR[static_cast<std::size_t>(n * 2)]));
                } else {
                    mixL[static_cast<std::size_t>(n)] =
                        static_cast<double>(decim4L.process(&osMixL[static_cast<std::size_t>(n * 4)]));
                    mixR[static_cast<std::size_t>(n)] =
                        static_cast<double>(decim4R.process(&osMixR[static_cast<std::size_t>(n * 4)]));
                }
            }

            // 4. Master Spatial FX, Sub Mono Lock, Limiter & Telemetry Capture
            const auto spaceCache = space.prepareChunk(globalMod, bpm);
            for (int n = 0; n < chunk; ++n) {
                double l = mixL[static_cast<std::size_t>(n)];
                double r = mixR[static_cast<std::size_t>(n)];
                space.processSample(l, r, spaceCache);

                const float fL = std::isfinite(l) ? static_cast<float>(l) : 0.0f;
                const float fR = std::isfinite(r) ? static_cast<float>(r) : 0.0f;
                outL[offset + n] = fL;
                outR[offset + n] = fR;

                blockPeakL = std::max(blockPeakL, std::abs(fL));
                blockPeakR = std::max(blockPeakR, std::abs(fR));

                spectrum.push(0.5f * (fL + fR));
                snap.outWaveL[static_cast<std::size_t>(waveWritePos)] = fL;
                snap.outWaveR[static_cast<std::size_t>(waveWritePos)] = fR;
                waveWritePos = (waveWritePos + 1) % kTelemetryWavePts;

                corrNum = corrNum * 0.999 + static_cast<double>(fL) * static_cast<double>(fR) * 0.001;
                corrDenL = corrDenL * 0.999 + static_cast<double>(fL) * static_cast<double>(fL) * 0.001;
                corrDenR = corrDenR * 0.999 + static_cast<double>(fR) * static_cast<double>(fR) * 0.001;
            }

            // Update telemetry snapshot at end of chunk
            visualPhaseSpin += (0.85 + 2.8 * maxVacG + 1.8 * leadFoldAmt) * chunkSec;
            if (visualPhaseSpin > 10000.0)
                visualPhaseSpin -= 10000.0;

            snap.effectiveFoldAmount = static_cast<float>(leadFoldAmt);
            snap.effectiveFoldSym = static_cast<float>(leadFoldSym);
            snap.effectiveFmIndex = static_cast<float>(leadFmIdx);
            snap.effectiveLpgHz = static_cast<float>(leadLpgHz);
            snap.effectiveLpgRes = static_cast<float>(leadLpgRes);
            snap.effectiveAcidHz = static_cast<float>(leadAcidHz);
            snap.effectiveAcidRes = static_cast<float>(leadAcidRes);
            snap.effectiveNoteHz = static_cast<float>(leadNoteHz);
            snap.ampEnvPeak = static_cast<float>(maxAmpEnv);
            snap.modEnvPeak = static_cast<float>(maxModEnv);
            snap.vactrolGlow = static_cast<float>(maxVacG);
            snap.vactrolFast = static_cast<float>(maxVacFast);
            snap.vactrolSlow = static_cast<float>(maxVacSlow);
            snap.accentSurge = static_cast<float>(std::clamp(maxAccent, 0.0, 1.0));
            snap.foldEnergy =
                static_cast<float>(std::clamp(chunkFoldEnergy / std::max(1.0, static_cast<double>(chunk)), 0.0, 1.0));
            snap.phaseSpin = static_cast<float>(visualPhaseSpin);
            snap.modSends = globalSends;
            snap.modulated = Matrix::shown(params, globalSums);
            for (int s = 0; s < kModSourceCount; ++s)
                snap.source[static_cast<std::size_t>(s)] = static_cast<float>(globalSrc[static_cast<std::size_t>(s)]);
            for (int m = 0; m < kModCount; ++m) {
                const auto idx = static_cast<std::size_t>(m);
                const auto lt = hba::dsp::resolveLaneTime(liveModCfg, m);
                snap.modTime[idx] = lt;
                snap.modPhases[idx] = static_cast<float>(hba::dsp::resolveLanePhase(liveModCfg, m, laneClock));
                snap.modClock[idx] = lt.mode == hba::dsp::LaneMode::freeRun      ? laneClock.freeSec
                                     : lt.mode == hba::dsp::LaneMode::freeRetrig ? laneClock.noteSec
                                     : lt.mode == hba::dsp::LaneMode::sync       ? laneClock.hostPpq
                                                                                 : laneClock.notePpq;
                snap.modValues[idx] = static_cast<float>(globalSrc[static_cast<std::size_t>(modulatorSource(m))]);
            }

            offset += chunk;
        }

        // Finalize block-level telemetry
        snap.peakL = blockPeakL;
        snap.peakR = blockPeakR;
        snap.limiterGrDb = space.lastGrDb;
        const double corrDen = std::sqrt(std::max(1.0e-12, corrDenL * corrDenR));
        snap.stereoCorr = static_cast<float>(std::clamp(corrNum / corrDen, -1.0, 1.0));
        snap.spectrum = spectrum.smoothed;
        snap.seqPitchStep = seq.pitchStep;
        snap.seqLockStep = seq.lockStep;
        snap.seqRunning = seq.running;
        snap.seqLatched = params.on(ParamId::seqLatch);
        snap.seqStepPhase = seq.stepPhase01;

        int actCount = 0;
        const bool snapPara = (voiceMode == VoiceMode::para);
        for (int vi = 0; vi < kMaxVoices; ++vi) {
            const auto& v = voices[static_cast<std::size_t>(vi)];
            auto& vt = snap.voices[static_cast<std::size_t>(vi)];
            vt.active = v.active;
            vt.midiNote = v.midiNote;
            vt.ampEnv = static_cast<float>(v.ampEnv.value);
            vt.vactrolG = static_cast<float>(snapPara ? paraConductance(v) : v.lpgL.conductance);
            vt.foldDrive = static_cast<float>(std::abs(v.lastFoldSample));
            if (v.active)
                ++actCount;
        }
        snap.activeVoices = actCount;
        snap.active = (actCount > 0 || blockPeakL > 1.0e-4f || blockPeakR > 1.0e-4f);
    }
};

// -----------------------------------------------------------------------------
// Engine public interface
// -----------------------------------------------------------------------------

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize) { impl_->prepare(sampleRate, maxBlockSize); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }

void Engine::setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING {
    impl_->osOverride.store((factor == 1 || factor == 2 || factor == 4) ? factor : 0, std::memory_order_relaxed);
}

int Engine::latencyForOversampling(int factor) noexcept HBA_NONBLOCKING {
    if (factor == 4)
        return 2;
    if (factor == 2)
        return 2;
    return 0;
}

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }
void Engine::setSequence(const SeqPattern& seq) noexcept HBA_NONBLOCKING { impl_->sequence = seq; }

void Engine::syncParams(const Params& params) noexcept HBA_NONBLOCKING { impl_->syncParams(params); }
void Engine::resetExpression() noexcept HBA_NONBLOCKING { impl_->resetExpression(); }

void Engine::noteOn(int midiNote, float velocity, int memberChannel) noexcept HBA_NONBLOCKING {
    impl_->handleNoteOn(midiNote, velocity, memberChannel, impl_->hasLastParams ? &impl_->lastParams : nullptr);
}

void Engine::noteOff(int midiNote, int memberChannel, float releaseVelocity) noexcept HBA_NONBLOCKING {
    if (memberChannel >= 2) {
        for (auto& v : impl_->voices)
            if (v.gate && v.sourceNote == midiNote && v.memberChannel == memberChannel)
                v.ampEnv.setReleaseVelocity(releaseVelocity);
    }
    impl_->handleNoteOff(midiNote, memberChannel, impl_->hasLastParams ? &impl_->lastParams : nullptr);
}

void Engine::setSustain(bool down, int member) noexcept HBA_NONBLOCKING { impl_->setSustain(down, member); }

void Engine::allNotesOff(int member) noexcept HBA_NONBLOCKING {
    if (member > 0) {
        impl_->seq.clearMember(member);
        impl_->memberNotes.clearMidi(member);
        for (const auto& v : impl_->voices) {
            if (v.active && v.gate && v.memberChannel == member)
                impl_->voiceNoteOff(v.midiNote, member, false);
        }
        return;
    }
    dsp::SeqEventQueue q{};
    impl_->seq.clearAll(q);
    impl_->memberNotes.clear();
    impl_->touchActive = false;
    impl_->touchNoteCount = 0;
    for (auto& v : impl_->voices) {
        if (v.active)
            impl_->releaseVoice(v);
    }
}

void Engine::triggerPing(float strength) noexcept HBA_NONBLOCKING {
    const float clamped = std::clamp(strength, 0.1f, 1.4f);
    float cur = impl_->pendingPing.load(std::memory_order_relaxed);
    while (cur < clamped && !impl_->pendingPing.compare_exchange_weak(cur, clamped, std::memory_order_acq_rel)) {
    }
}

void Engine::setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING {
    impl_->memberBendRange = std::clamp(semitones, 1.0f, 96.0f);
}
void Engine::setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    if (channel >= 0 && channel <= 16)
        impl_->chanBendSt[static_cast<std::size_t>(channel)] = std::clamp(semitones, -96.0f, 96.0f);
}
void Engine::setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING {
    if (channel >= 0 && channel <= 16)
        impl_->chanPressure[static_cast<std::size_t>(channel)] = std::clamp(norm01, 0.0f, 1.0f);
}
void Engine::setChannelSlide(int channel, float normMinus1To1) noexcept HBA_NONBLOCKING {
    if (channel >= 0 && channel <= 16)
        impl_->chanSlide[static_cast<std::size_t>(channel)] = std::clamp(normMinus1To1, -1.0f, 1.0f);
}
void Engine::setNotePressure(int midiNote, float norm01, int member) noexcept HBA_NONBLOCKING {
    impl_->notePressure.set(midiNote, std::clamp(norm01, 0.0f, 1.0f), member);
}
void Engine::clearNotePressures(int member) noexcept HBA_NONBLOCKING { impl_->notePressure.clear(member); }

void Engine::setTouchPlayState(bool active, int midiNote, int chordMode) noexcept HBA_NONBLOCKING {
    constexpr std::array<std::array<int, 4>, 4> kChords{{
        {0, -1, -1, -1}, // 0: Single note
        {0, 7, 12, -1},  // 1: Power fifth + octave
        {0, 3, 7, 10},   // 2: Minor 7th
        {0, 4, 7, 11},   // 3: Major 7th
    }};
    const int cm = std::clamp(chordMode, 0, 3);
    const int base = std::clamp(midiNote, 12, 108);

    std::array<int, 4> nextNotes{};
    int nextCount = 0;
    if (active) {
        for (int i = 0; i < 4; ++i) {
            const int off = kChords[static_cast<std::size_t>(cm)][static_cast<std::size_t>(i)];
            if (off >= 0)
                nextNotes[static_cast<std::size_t>(nextCount++)] = std::clamp(base + off, 0, 127);
        }
    }

    // Release notes no longer in the touch chord.
    for (int i = 0; i < impl_->touchNoteCount; ++i) {
        const int oldN = impl_->touchNotes[static_cast<std::size_t>(i)];
        bool kept = false;
        for (int j = 0; j < nextCount; ++j) {
            if (nextNotes[static_cast<std::size_t>(j)] == oldN) {
                kept = true;
                break;
            }
        }
        if (!kept) {
            impl_->handleNoteOff(oldN, hba::dsp::MemberNotes::kAudition,
                                 impl_->hasLastParams ? &impl_->lastParams : nullptr);
        }
    }

    // Trigger newly added notes.
    for (int j = 0; j < nextCount; ++j) {
        const int newN = nextNotes[static_cast<std::size_t>(j)];
        bool already = false;
        for (int i = 0; i < impl_->touchNoteCount; ++i) {
            if (impl_->touchNotes[static_cast<std::size_t>(i)] == newN) {
                already = true;
                break;
            }
        }
        if (!already) {
            impl_->handleNoteOn(newN, 0.85f, hba::dsp::MemberNotes::kAudition,
                                impl_->hasLastParams ? &impl_->lastParams : nullptr);
        }
    }

    impl_->touchActive = active;
    impl_->touchNotes = nextNotes;
    impl_->touchNoteCount = nextCount;
}

void Engine::process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                     float* outR, int numSamples) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, expression, outL, outR, numSamples);
}

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING {
    const Params high = Matrix::ends(params, routes).second;
    const auto mode = static_cast<LpgMode>(params.choice(ParamId::lpgMode));
    double release = high[ParamId::ampRelease];
    double gate = 0.0;
    if (mode != LpgMode::lp) {
        // The gate stays open while its slow trap empties, and the mod envelope can go on lighting it.
        if (mode != LpgMode::ping && high[ParamId::lpgEnvAmt] > 0.0f)
            release = std::max(release, static_cast<double>(high[ParamId::modRelease]));
        gate = 3.6 * dsp::VactrolLpg::slowSeconds(high[ParamId::lpgDecay], high[ParamId::lpgDamp]);
    }
    return release * 0.001 * (4.0 / 3.0) + 0.05 + gate +
           dsp::SpaceFx::tailSeconds(high, impl_->lastBpm.load(std::memory_order_relaxed));
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->snap; }

// -----------------------------------------------------------------------------
// Direct Offline DSP Truth-Test Hooks
// -----------------------------------------------------------------------------

void Engine::measureAcidFilterBlock(AcidModel model, double cutoffHz, double res, double drive, double sampleRate,
                                    const double* in, double* out, int numSamples) {
    dsp::AcidFilter filt;
    filt.reset();
    for (int i = 0; i < numSamples; ++i)
        out[i] = filt.process(in[i], model, cutoffHz, res, drive, sampleRate, drive > 1.0e-6);
}

void Engine::measureLpgBlock(LpgMode mode, double baseCutoffHz, double res, double conductance, double sampleRate,
                             const double* in, double* out, int numSamples) {
    dsp::VactrolLpg lpg;
    lpg.reset();
    for (int i = 0; i < numSamples; ++i)
        out[i] = lpg.processAudio(in[i], mode, baseCutoffHz, res, conductance, sampleRate, false);
}

void Engine::measureWavefolderBlock(FoldModel model, double foldAmount, double foldSym, double /*sampleRate*/,
                                    const double* in, double* out, int numSamples) {
    dsp::Adaa2Wavefolder folder;
    folder.reset();
    const double drive = law::foldDriveGain(foldAmount);
    const double bias = law::foldBiasOffset(foldSym);
    for (int i = 0; i < numSamples; ++i)
        out[i] = folder.processCore(model, in[i] * drive + bias);
}

} // namespace vr
