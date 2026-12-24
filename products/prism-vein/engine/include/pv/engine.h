// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Prism Vein's real-time engine. The input splits at Sub Lock (an LR4 crossover): the sub passes untouched (mono
// with Sub Mono); above it the transient shield lets hits through, and the body is coloured by one of four engines
// pulling it toward the chord (a progression stepping with the host's bars, or a MIDI chord):
// - Lattice: a TPT band-pass mode at every partial of every chord note (exact pitch, exact decay; any series,
//   stretched), zero latency;
// - Comb: a waveguide comb per chord note, in tune, with drive inside its loop, zero latency;
// - Vocoder: the body's band envelopes laid on a carrier (the sidechain, or the chord as saws, pulses or tuned
//   noise), through a 4x STFT (pv/resonator.h spectralFftSize);
// - Freeze: a spectral cloud of what came in, held and sung back on the chord's partials.
// Then the vowel's formants, the Bark auto-tame, a level matcher (the colour sits at the dry body's loudness), the
// Color mix, oversampled ADAA2 grit, the air shelf, the sub and the hits back in phase, and the ceiling. Modulation
// runs every 32 samples: four Motion modulators and eight macros among 21 sources, through a 32-slot matrix.
// Everything it plays it reports as played (pv/telemetry.h); every formula it plays is in core (pv/resonator.h).
#pragma once

#include "pv/banks.h"
#include "pv/chords.h"
#include "pv/modulation.h"
#include "pv/modulators.h"
#include "pv/params.h"
#include "pv/resonator.h"
#include "pv/telemetry.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/random.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transient_split.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>

namespace pv {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
};

class Engine {
  public:
    // Sources, routes, the chord and every coefficient are read every kControlStride samples on a persistent
    // counter, so the output never depends on the host's block size.
    static constexpr int kControlStride = 32;

    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // `oversamplingFactor` (1, 2 or 4; kQualityFactors) sets the grit's oversampling, which changes the latency, so
    // hosts re-prepare when Quality (or Latency) changes.
    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 2);
    void reset() noexcept HBA_NONBLOCKING;
    // Empties what the effect holds of its input and keeps the chord, notes and controllers: a host's bypass ends
    // with nothing from before it.
    void clearAudio() noexcept HBA_NONBLOCKING;

    void setParams(const Params& params) noexcept HBA_NONBLOCKING;
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { routes_ = routes; }
    void setCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { curves_ = curves; }
    void setChords(const Chords& chords) noexcept HBA_NONBLOCKING;
    void setTransport(const Transport& transport) noexcept HBA_NONBLOCKING { transport_ = transport; }

    hba::dsp::ExpressiveChord& members() noexcept HBA_NONBLOCKING { return members_; }
    void noteOn(int midiNote, float velocity) noexcept HBA_NONBLOCKING;
    void noteOff(int midiNote) noexcept HBA_NONBLOCKING;
    void setSustainPedal(bool down) noexcept HBA_NONBLOCKING;
    void setPitchBend(float semitones) noexcept HBA_NONBLOCKING;
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING;
    void setPressure(float norm01) noexcept HBA_NONBLOCKING;
    void resetControllers() noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    // The STFT's latency in Spectral mode (every engine is aligned to it, so switching engines never moves the
    // sound), plus the grit's. The Latency mode and Quality are read at prepare() only.
    int latencySamples() const noexcept HBA_NONBLOCKING;
    // How long the output keeps sounding once the input falls silent, at these settings and as far as the routes
    // can move them, down to -90 dBFS from a full-scale input. Infinite where it sounds on its own: Freeze and the
    // demo loop.
    double tailSeconds(const Params& params, const ModRoutes& routes, bool mpe = false) const noexcept;
    int oversamplingFactor() const noexcept HBA_NONBLOCKING { return preparedOsFactor_; }
    // The grit stage alone: the oversampler's round trip plus the shaper's one-sample ADAA register.
    static int gritLatencySamples(int oversamplingFactor);

    // `sidechainL/R` may be null when no sidechain bus is connected.
    void process(const float* inL, const float* inR, const float* sidechainL, const float* sidechainR, float* outL,
                 float* outR, int numSamples) noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING { return telemetry_; }

    // For measurements (tests, offline tools): holds the level matcher at unity, so what is measured is the engine
    // alone.
    void holdLevelMatch(bool hold) noexcept HBA_NONBLOCKING { holdMatch_ = hold; }

  private:
    struct Buffers;
    using Stft = hba::dsp::StereoStft<kMaxSpectralFft>;

    void updateControl(bool hasSidechain) noexcept HBA_NONBLOCKING;
    void updateChord(const Params& played, double bendSt) noexcept HBA_NONBLOCKING;
    void clearTail() noexcept HBA_NONBLOCKING;
    void updateLatticeTame(const Params& played) noexcept HBA_NONBLOCKING;
    void processFrame(Stft::FrameBuffers& fb) noexcept HBA_NONBLOCKING;
    void analyse(float in, float out) noexcept HBA_NONBLOCKING;
    void synthesizeDemoSample(double& outL, double& outR) noexcept HBA_NONBLOCKING;
    double carrierSample(double& right) noexcept HBA_NONBLOCKING;
    void registerHit() noexcept HBA_NONBLOCKING;

    double sampleRate_ = 48000.0;
    double invSr_ = 1.0 / 48000.0;
    int maxBlockSize_ = 512;

    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    Chords chords_ = defaultChords();
    Transport transport_{};

    std::array<std::uint8_t, 128> held_{};
    std::array<std::uint8_t, 128> sustained_{};
    std::array<std::uint8_t, 128> latched_{};
    int heldCount_ = 0;
    int sustainedCount_ = 0;
    int latchedCount_ = 0;
    bool sustainDown_ = false;
    bool prevHold_ = false;
    double velocity_ = 0.0;
    double bendSt_ = 0.0;
    double wheel_ = 0.0;
    double pressure_ = 0.0;

    // Clocks: the host's position (free-running when it stops), the note's (from the last hit), a free clock, and
    // the note time of the last hit's end. Spin Rate integrated.
    double hostPpq_ = 0.0;
    double notePpq_ = 0.0;
    double noteSec_ = 0.0;
    double freeSec_ = 0.0;
    hba::core::ModPlayback<Motion> modPlayback_{};
    double releasePpq_ = -1.0;
    std::uint32_t hitCount_ = 0;
    std::int64_t lastHitSample_ = -1;
    std::int64_t samples_ = 0;
    double spinCycles_ = 0.0;

    // The control tick's results, for the samples after it.
    struct Control {
        Params played = Params::defaults();
        ModSourceValues sources{};
        std::array<float, kModSlotCount> sends{};
        std::array<double, kModCount> modSends{};
        std::array<float, kModCount> modPhase{};
        ModConfigs mods{};
        hba::dsp::LaneClock clock{};
        double targetInGain = 1.0;
        double targetOutGain = 1.0;
        double targetSubGain = 1.0;
        double targetCeilingGain = 1.0;
        double targetColor = 0.7;
        double targetGrit = 0.1;
        double targetTalk = 0.0;
        double matchTarget = 1.0;
        double matchCoef = 1.0;
        double matchPowCoef = 0.0;
        bool frozen = false;
        bool midiWaiting = false;
        double carrierWeight = 0.0;
        std::array<PanGains, kMaxVoices> carrierPan{};
        hba::dsp::BiquadCoefs air{}, airStep{}; // the shelf as played, and what it moves by each sample until `airEnd`
        hba::dsp::BiquadCoefs airEnd{};
        hba::dsp::BiquadCoefs combTame{};
        std::array<hba::dsp::SvfCoefs, 3> formant{};
        std::array<double, 3> formantGain{};
        double combTameCutDb = 0.0;
    };
    Control control_{};
    int controlCountdown_ = 0;

    // Rate-only smoothing coefficients computed once in prepare().
    double smCoef_ = 0.0;
    int switchSamples_ = 240; // 5 ms: Sub Mono's and the shaper's fades
    double weightCoef_ = 0.0;
    double airCoef_ = 0.0;
    double gateCoef_ = 0.0;
    double matchCoef_ = 0.0;
    double matchFallCoef_ = 0.0;
    double powCoef_ = 0.0;
    double fastCoef_ = 0.0;
    double rmsAttack_ = 0.0;
    double rmsRelease_ = 0.0;
    double grRelease_ = 0.0;
    double frozenCoef_ = 0.0;
    double scDecayCoef_ = 0.0;
    double combEnvCoef_ = 0.0;

    // The chord as played: the voices' frequencies gliding (log2), the slot, the notes.
    hba::dsp::ExpressiveChord members_;
    struct String {
        std::uint64_t strike = 0;
        std::size_t member = 0;
        double envelope = 0;
    };
    std::array<String, kMaxVoices> strings_{};
    bool playingStrings_ = false;
    bool updateStrings(const Params& played, double bendSt, int octave, bool hold) noexcept HBA_NONBLOCKING;
    Voices voices_{};
    std::array<double, kMaxVoices> voiceLog2_{};
    std::array<int, kMaxVoices> notes_{};
    int noteCount_ = 0;
    Chord chordNow_{};
    ProgressionPlace place_{};
    std::int64_t lastStep_ = -1;
    int lastSlot_ = -1;
    std::uint16_t lastMidiMask_ = 0;
    double random_ = 0.0;
    std::uint32_t chordChanges_ = 0;
    bool midiChord_ = false;

    // Engines and their crossfade weights (lattice, comb, vocoder, freeze), and the STFT's state.
    std::array<double, kEngineCount> engineWeight_{1.0, 0.0, 0.0, 0.0};
    std::unique_ptr<Buffers> buf_;
    // The spectral engines' weight as it is heard: the STFT holds its input back by its latency, and so does this.
    hba::dsp::DelayLine<double> spectralWeight_{};
    bool stftRunning_ = false;
    int stftFrames_ = 0; // frames since the STFT was emptied, up to the four that fill its window
    bool stftCutIn_ = false; // it was emptied while the input played, not after a reset
    bool latticeRunning_ = false, combRunning_ = false;
    // An engine below this crossfade weight is not run (and its state is cleared).
    static constexpr double kEngineAudible = 1.0e-4;
    bool zeroLatency_ = false; // Latency as prepared
    float freezeFade_ = 0.0f;
    double frozenFade_ = 0.0; // the Lattice's and Comb's input let go while Freeze holds them
    bool freezeCaptured_ = false;
    bool prevFreeze_ = false;
    int vocoderBands_ = -1;

    // The split, the shield and the alignment of everything to the STFT's latency.
    hba::dsp::Lr4Split splitL_{}, splitR_{};
    hba::dsp::Lr4Highpass wetHpL_{}, wetHpR_{};
    hba::dsp::SvfCoefs splitCoefs_{};
    double splitHz_ = -1.0;
    hba::dsp::TransientSplit shield_{};
    hba::dsp::DelayLine<double> subDelayL_{}, subDelayR_{};
    hba::dsp::DelayLine<double> transDelayL_{}, transDelayR_{};
    hba::dsp::DelayLine<double> bodyDelayL_{}, bodyDelayR_{};
    hba::dsp::DelayLine<double> wetDelayL_{}, wetDelayR_{};
    std::array<hba::dsp::BiquadState, 2> combTame_{};
    double combEnv_ = 0.0;
    std::array<std::array<hba::dsp::SvfState, 3>, 2> formantState_{};

    // Levels: the input's and sidechain's followers, the shield's last hit, the matcher.
    double inputRms_ = 0.0;
    double sidechainRms_ = 0.0;
    double dryPow_ = 0.0;
    double dryFast_ = 0.0; // the dry's power over ~15 ms: has the input stopped?
    double wetPow_ = 0.0;
    bool holdMatch_ = false;
    // The matcher after a change of sound (pv/resonator.h): the engine it knows, whether the colour's shape jumped, the
    // time it averages over (the dry's power at that length beside the wet's), and the gain it had.
    std::optional<EngineMode> matchEngine_;
    bool colourJumped_ = false;
    double matchWindow_ = kMatchSeconds;
    double matchPow_ = 0.0;
    double matchCeiling_ = 1.0;
    double prevTransient_ = 0.0;

    // The grit (oversampled ADAA2), the air shelf, the DC blockers and the ceiling.
    EngineMode activeEngine() const noexcept HBA_NONBLOCKING;
    int preparedOsFactor_ = 2;
    int gritLatency_ = 0;
    hba::dsp::Oversampler osL_{}, osR_{}, alignOsL_{}, alignOsR_{};
    double alignZ1L_ = 0.0, alignZ1R_ = 0.0;
    hba::dsp::MultiShaperAdaa2 shaperL_{}, shaperR_{};
    hba::dsp::ShaperModel shaperFrom_ = hba::dsp::ShaperModel::tube, shaperTo_ = hba::dsp::ShaperModel::tube;
    hba::dsp::BiquadState airL_{}, airR_{};
    hba::dsp::DcBlocker dcL_{}, dcR_{};
    double grEnv_ = 1.0;

    hba::dsp::Smoother smInput_{}, smOutput_{}, smSub_{}, smColor_{}, smShield_{}, smGrit_{}, smSplit_{}, smTalk_{};
    hba::dsp::Smoother smMidiGate_{}, smMatch_{}, smAirDb_{};
    hba::dsp::Ramp subMono_{}, shaperMix_{};

    // The carrier's oscillators (one per voice, and its octave for Shimmer), its noise, and the frozen partials' walk.
    std::array<double, kMaxVoices> carrierPhase_{};
    std::array<double, kMaxVoices> carrierOctavePhase_{};
    hba::dsp::XorShift32 noise_{};
    hba::dsp::XorShift32 jitter_{};

    // The resonators' shape as smoothed between control ticks.
    struct ShapeSmooth {
        double decayLog = 0.0, damp = 0.0, tilt = 0.0, partials = 0.0, stretch = 0.0, width = 0.0, spin = 0.0;
    };
    ShapeSmooth shapeSmooth_{};
    bool shapePrimed_ = false;

    // The built-in demo: a neuro reese and a break.
    double demoPhase1_ = 0.0, demoPhase2_ = 0.0, demoPhaseSub_ = 0.0, demoStepPhase_ = 0.0;
    int demoStep_ = 0;
    double demoKickEnv_ = 0.0, demoKickPhase_ = 0.0, demoSnareEnv_ = 0.0, demoHatEnv_ = 0.0;
    hba::dsp::SvfState demoReeseL_{}, demoReeseR_{}, demoSnare_{};
    hba::dsp::SvfCoefs demoSnareCoefs_{};
    double demoKickDecay_ = 0.9996, demoSnareDecay_ = 0.9997, demoHatDecay_ = 0.9988;
    hba::dsp::XorShift32 demoRng_{};

    int analysePos_ = 0;
    int analyseHop_ = 0;

    TelemetrySnapshot telemetry_{};
};

} // namespace pv
