// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sb/formulas.h"
#include "sb/micro_room.h"
#include "sb/modal_models.h"
#include "sb/modulation.h"
#include "sb/params.h"
#include "sb/performance.h"
#include "sb/telemetry.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/allpass.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/svf.h>

#include <array>
#include <cstdint>
#include <span>

namespace sb {

inline constexpr int kMaxVoices = 4;
// A voice stolen while all kMaxVoices are busy moves to one of these and fades out over kStealFadeSeconds.
inline constexpr int kReleaseVoices = 2;
inline constexpr double kStealFadeSeconds = 0.002;

// Where the host's transport stands at the start of a block (the LFO's Sync mode follows it while it plays).
struct Transport {
    double bpm = 120.0;
    double ppq = 0.0;
    bool playing = false;
};

struct AlignResult {
    float bodyPhaseDeg = 90.0f;
    float shellOffsetMs = 0.0f;
    bool shellInvert = false;
    float wireOffsetMs = 0.0f;
    bool wireInvert = false;
    float beforeLockPct = 0.0f;
    float afterLockPct = 0.0f;
};

class Engine {
  public:
    Engine() = default;

    // Allocates / prepares buffers. Call off the audio thread.
    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 4);
    void reset() noexcept HBA_NONBLOCKING;
    int latencySamples() const noexcept HBA_NONBLOCKING;
    int oversamplingFactor() const noexcept HBA_NONBLOCKING { return oversamplingFactor_; }

    // The matrix and the drawn curves (audio thread, or before processing).
    void setModWheel(float value) noexcept HBA_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING;
    void setCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING;
    const ModRoutes& routes() const noexcept HBA_NONBLOCKING { return routes_; }

    // Trigger an articulation (pads, tests, renderers) or a MIDI note. Audio thread. trigger() starts the voice
    // from the Params of the last process() or noteOn() call, at the song position the last process() reached; `note`
    // is the Note source's MIDI note. A hit struck while the Bypass parameter is on is not played.
    void trigger(Articulation art, float velocity = 1.0f, float pitchRatio = 1.0f,
                 int note = 60) noexcept HBA_NONBLOCKING;
    void noteOn(int midiNote, float velocity, const Params& params) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    // Audio thread. With numSamples <= 0 or a null buffer it only stores `params` and the song position for the next
    // trigger(), so a block's first hit reads its own. While the Bypass parameter is on it writes silence; the
    // hits it found sounding end there, and the LFO's clocks run on. Without a transport, the LFO's Sync mode runs on
    // a clock of its own at 120 BPM.
    void process(const Params& params, const Transport& transport, float* outL, float* outR,
                 int numSamples) noexcept HBA_NONBLOCKING;
    void process(const Params& params, float* outL, float* outR, int numSamples) noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING { return telemetry_; }

    // Offline: every hit's body, shell and wire, a sample each, as its lock meter takes them (mono, aligned, before
    // the meter's low-pass), as far as `layers` reaches. An empty span stops it.
    void captureLockLayers(std::span<std::array<double, 3>> layers) noexcept { lockLayers_ = layers; }
    // The samples of a hit the lock meter reads.
    int lockWindowSamples() const noexcept { return lockWindowSamples_; }

    // Seconds until a hit under these parameters has rung down by 60 dB, with every route at its longest: the
    // host's tail length.
    static double tailSeconds(const Params& params, const ModRoutes& routes = {}) noexcept;

  private:
    struct ModeOsc {
        double re = 0.0;
        double im = 0.0;
        double baseFreqHz = 200.0;
        double cosW = 1.0;
        double sinW = 0.0;
        double decayCoef = 0.999;
        double gainL = 0.0;
        double gainR = 0.0;
        double excWeight = 0.0;
    };

    using AllpassPair = hba::dsp::AllpassPair;

    // The destinations a voice reads every sample, and what it makes of them.
    enum class Tone : std::uint8_t {
        bodyHz,
        pitchDrop,
        pitchCurve,
        bodyFm,
        bodyFmRatio,
        bodyLevel,
        shellTension,
        shellLevel,
        wireBuzz,
        clickAmt,
        clickTone,
        wireDuck,
        wireTone,
        wireWidth,
        wireLevel,
        punch,
        count
    };
    static constexpr int kToneCount = static_cast<int>(Tone::count);
    using ToneValues = std::array<double, kToneCount>;
    struct VoiceTone {
        double bodyHz = 185.0;
        double pitchDropSt = 0.0;
        double dropShapeExp = 1.0;
        double bodyFm = 0.0;
        double bodyFmRatio = 1.0;
        double bodyLevel = 0.0;
        double shellTension = 0.0;
        double shellLevel = 0.0;
        double wireBuzz = 0.0;
        double clickAmt = 0.0;
        double wireDuck = 0.0;
        double wireWidth = 0.0;
        double wireLevel = 0.0;
        double clickToneHz = 4800.0;
        double wireToneHz = 6000.0;
    };
    struct LayerGates {
        bool body = true, shell = true, wire = true;
    };

    struct Voice {
        bool active = false;
        std::uint32_t triggerId = 0;
        int midiNote = -1;
        Articulation art = Articulation::main;
        double velocity = 1.0;
        double pitchRatio = 1.0;
        double ageSamples = 0.0;
        double fadeOutGain = 1.0;
        double bodyFadeGain = 1.0;
        double releaseStep = 0.0; // > 0: a stolen voice in a release slot, fading linearly to silence
        bool stealing = false;
        bool bodyStealing = false;

        // Its modulation: the hit's sources, its envelopes' times, the performance values its hit took.
        double noteSource = 0.0;
        double randomSource = 0.0;
        double env1Ms = 300.0;
        double env2Ms = 80.0;
        double hitTight = 0.0;
        double hitMetal = 0.0;
        // How hard it plays (its Force as the hit took it): its layers' gain and its shell's tension bend.
        double force = 1.0;
        double dynamicsGain = 1.0;
        StrikeWidth width{};
        ClapExciter clap{};
        // Every destination as this voice last played it (at its hit, or its latest sample).
        std::array<float, kModDestCount> played{};

        // What it reads every sample, and the filters made from it.
        VoiceTone tone{};
        hba::dsp::SvfCoefs clickCoefs{}, wireBpCoefs{}, wireHpCoefs{};
        double crushInc = 0.1;

        // Layer 1: Fundamental Body
        double bodyPhase = 0.0;
        double fmPhase = 0.0;
        double bodyEnv = 0.0;
        double dropU = 0.0;    // Drop Times since the hit
        double dropStep = 0.0; // per sample
        double bodyDecayCoef = 0.0;

        // Layer 2: 24-Mode Modal Shell
        std::array<ModeOsc, kModeCount> modes{};
        double shellEnergy = 0.0;
        double malletChirpPhase = 0.0;
        MalletType malletType = MalletType::woodStick;

        // Layer 3: Transient-Ducked Wire & Click
        std::uint32_t rngL = 0x12345678u;
        std::uint32_t rngR = 0x9e3779b9u;
        double wireEnv = 0.0;
        double clickEnv = 0.0;
        double duckEnv = 0.0;
        double wireDecayCoef = 0.0;
        double duckDecayCoef = 0.0;
        double crushHoldL = 0.0;
        double crushHoldR = 0.0;
        double crushPhase = 0.0;
        hba::dsp::SvfState wireBpL{}, wireBpR{}, wireHpL{}, wireHpR{}, clickBp{}, malletLp{};

        // Per-voice deterministic variation offsets (0 when humanize == 0)
        double humPitchMult = 1.0;
        double humDecayMult = 1.0;
        double humStrikeOff = 0.0;
    };

    // Every hit and all the audio still in the effects gone; the clocks, the mod wheel and the matrix stay.
    void silence() noexcept HBA_NONBLOCKING;
    void startVoice(Voice& v, Articulation art, double vel, double pitchRatio, int midiNote,
                    const Params& params) noexcept HBA_NONBLOCKING;
    double nextNoise(std::uint32_t& state) noexcept HBA_NONBLOCKING;
    void releaseVoice(Voice& v) noexcept HBA_NONBLOCKING;
    void updateDisperserTargets(double dispHz) noexcept HBA_NONBLOCKING;

    // Modulation.
    void classifyRoutes() noexcept HBA_NONBLOCKING;
    double lfoAt(double hostPpq) noexcept HBA_NONBLOCKING;
    void voiceSources(const Voice& v, ModSourceValues& s, bool envelopes) const noexcept HBA_NONBLOCKING;
    VoiceTone toneOf(const ToneValues& t, double metal, LayerGates gates) const noexcept HBA_NONBLOCKING;
    void setToneFilters(Voice& v, bool click, bool wire) const noexcept HBA_NONBLOCKING;
    void sampleTone(Voice& v, LayerGates gates) noexcept HBA_NONBLOCKING;
    const Voice* newestVoice() const noexcept HBA_NONBLOCKING;
    // Telemetry's sinceHit: the samples counted since the last trigger, -1 before any hit.
    void publishSinceHit() noexcept HBA_NONBLOCKING {
        telemetry_.sinceHit =
            triggerSeq_ > 0 ? static_cast<float>(static_cast<double>(sinceHit_) / sampleRate_) : -1.0f;
    }
    void publishModulation(const Params& params, const std::array<double, kModDestCount>& blockPlayed,
                           const Performance& blockPerf) noexcept HBA_NONBLOCKING;

    double sampleRate_ = 48000.0;
    int oversamplingFactor_ = 4;
    std::uint32_t triggerSeq_ = 0;

    // [0, kMaxVoices) take new hits; the rest are release slots for stolen voices.
    std::array<Voice, kMaxVoices + kReleaseVoices> voices_{};
    Params cachedParams_ = Params::defaults();
    bool bypassed_ = false; // the Bypass parameter at the last block

    // The matrix (a new engine has the default patch's: Velocity -> Force), its routes sorted by when they
    // are read, and the curves.
    ModRoutes routes_ = defaultRoutes();
    hba::core::ModMapTables<kModSlotCount> mapTables_{};
    ModCurves curves_ = defaultModCurves();
    std::array<std::uint8_t, kModSlotCount> sampleRoutes_{};
    int sampleRouteCount_ = 0;
    std::array<bool, kToneCount> toneTouched_{};
    ToneValues toneBase_{};
    WireColor blockWireColor_ = WireColor::snareWire;
    bool sampleUsesEnvelopes_ = false;
    bool sampleUsesLfo_ = false;

    // The LFO's clocks, and its value now.
    double ppqNow_ = 0.0; // the song's place; with the song stopped it runs on from there
    long long freeSamples_ = 0;
    long long sinceHit_ = 0;
    double quartersSinceHit_ = 0.0;
    hba::dsp::LanePlayback lfoPlayback_{};
    double lfoValue_ = 0.0;
    double lfoPhase_ = 0.0;
    std::array<hba::dsp::LaneConfig, 1> lfoCfg_{};
    std::array<hba::dsp::Curve, 1> lfoCurve_{};
    ModSourceValues macroValues_{};

    // Rate-scaled constants.
    double noiseScale_ = 1.0;
    WireLowpass wireLowpassL_{sampleRate_}, wireLowpassR_{sampleRate_};
    int tensionInterval_ = 8;
    double clickBurstSamples_ = 5.0;
    double settleSamples_ = 64.0;

    // Alignment micro-delays (stereo L/R for Body, Shell, Wire) + smoothers
    DelayBuf delBodyL_{}, delBodyR_{};
    DelayBuf delShellL_{}, delShellR_{};
    DelayBuf delWireL_{}, delWireR_{};
    hba::dsp::Smoother bodyDelSmooth_{};
    hba::dsp::Smoother shellDelSmooth_{};
    hba::dsp::Smoother wireDelSmooth_{};

    // The disperser's matched all-pass pairs in series (L/R). The pair budget and corner
    // glide per sample; a pair joins with cleared state as an exact identity (c = -1) and eases to its corner.
    std::array<AllpassPair, kDisperserPairs> dispL_{};
    std::array<AllpassPair, kDisperserPairs> dispR_{};
    std::array<double, kDisperserPairs> dispTargetC_{};
    std::array<bool, kDisperserPairs> dispActive_{};
    hba::dsp::Smoother dispBudgetSmooth_{};
    hba::dsp::Smoother dispHzSmooth_{};
    double dispHzNow_ = -1.0;

    // Scoop (bell and shelf) & stereo room
    Biquad scoopBellL_{}, scoopBellR_{};
    Biquad scoopShelfL_{}, scoopShelfR_{};
    MicroRoom room_{};
    bool scoopRunning_ = false, roomRunning_ = false;

    // Oversampler + ADAA2 shaper + mono-below split (LR4) + DC blocker + limiter
    hba::dsp::Oversampler oversamplerL_{};
    hba::dsp::Oversampler oversamplerR_{};
    hba::dsp::MultiShaperAdaa2 shaperL_{};
    hba::dsp::MultiShaperAdaa2 shaperR_{};
    hba::dsp::Lr4Split subSplitL_{};
    hba::dsp::Lr4Split subSplitR_{};
    hba::dsp::DcBlocker dcL_{};
    hba::dsp::DcBlocker dcR_{};
    hba::dsp::Limiter limiter_{};

    hba::dsp::Smoother outGainSmooth_{};
    hba::dsp::Smoother driveSmooth_{};
    hba::dsp::DelayLine<double> referenceDelay_;
    double inputPower_ = 0.0, scaledPower_ = 0.0, driveReference_ = 1.0;

    // The lock meter's measurement of the last hit (telemetry_.phaseLockPct), over its first 14 ms
    bool measuringLock_ = false;
    int lockSample_ = 0;
    double lockBandBodySq_ = 0.0;
    double lockBandOtherSq_ = 0.0;
    double lockBandSumSq_ = 0.0;
    double lockLpBody_ = 0.0;
    double lockLpOther_ = 0.0;
    int lockWindowSamples_ = 672; // 14 ms transient lock window
    std::span<std::array<double, 3>> lockLayers_{};

    TelemetrySnapshot telemetry_{};
};

// Offline Auto Phase-Align solver (allocates; never call on the audio thread): the body's phase, and the shell's and
// the wire's offsets and polarities, at which the lock meter reads highest for a full hit as the matrix, the curves and
// the mod wheel play it. It returns the parameters to set, whatever their routes add. The offsets it plays run from 0
// to 3.2 ms (shell) and 2 ms (wire), so the body is not delayed off the DAW grid; where none of them reads higher than
// the alignment `params` has, it returns that one. A layer that is silent or muted keeps its offset and polarity.
AlignResult solveAutoAlign(const Params& params, const ModRoutes& routes, const ModCurves& curves, float wheel,
                           double sampleRate = 48000.0);

} // namespace sb
