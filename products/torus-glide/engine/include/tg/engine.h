// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Torus Glide's real-time engine: one root or five independent MPE fingers (Spiral's partial bank, Copedent's
// chord scenes, Mobius' wrapped torus), a mono Sub-Anchor under an LR4 crossover, the oversampled ADAA2 shaper,
// eight filter modes, the Risset gate, the stereo Space, and the shared modulation (four Motion modulators, the
// envelope, expression, the pad and eight macros through a 32-slot matrix, read every 32-sample control tick).
// Everything it plays it reports as played (tg/telemetry.h), and its pitch, bell, gate, filter and shaper come from
// the formulas the editor draws (tg/manifold.h).
#pragma once

#include "tg/chord_matrix.h"
#include "tg/manifold.h"
#include "tg/modulation.h"
#include "tg/modulators.h"
#include "tg/mpe_pitch.h"
#include "tg/params.h"
#include "tg/telemetry.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/freq_shift.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transport_run.h>
#include <hba/dsp/va_filter.h>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace tg {

struct Transport {
    double bpm = 172.0;
    double ppq = 0.0;
    bool playing = false;
    // How long the host's whole block is, which the plug-in may play in slices (hba/dsp/transport_run.h).
    double blockSeconds = hba::dsp::TransportRun::kLongestBlockSeconds;
};

struct OutMidiEvent {
    std::uint8_t data[3]{0, 0, 0};
    int size = 0;
    int sampleOffset = 0;
};

struct OutMidiBuffer {
    static constexpr int kCapacity = 256;
    std::array<OutMidiEvent, kCapacity> events{};
    int count = 0;

    void clear() noexcept HBA_NONBLOCKING { count = 0; }
    void push(int offset, std::uint8_t b0, std::uint8_t b1, std::uint8_t b2, int size = 3) noexcept HBA_NONBLOCKING {
        if (count >= kCapacity)
            return;
        auto& e = events[static_cast<std::size_t>(count++)];
        e.data[0] = b0;
        e.data[1] = b1;
        e.data[2] = b2;
        e.size = size;
        e.sampleOffset = offset;
    }
};

// One channel of the filter stage, as the engine runs it on the stereo body at the base rate: the mode's filter
// from manifold::FilterCoefs (computed once per control tick). Each mode keeps its own state. The engine's filter
// is two of these; tests probe one against manifold::filterResponse.
class FilterChannel {
  public:
    void reset(std::uint32_t seed) noexcept HBA_NONBLOCKING;
    // `shiftSign` +1 for the left channel, -1 for the right (FreqShift shifts them opposite ways).
    double process(const manifold::FilterCoefs& c, double x, double shiftSign,
                   const hba::dsp::HilbertCoefs& hilbert) noexcept HBA_NONBLOCKING;

  private:
    hba::dsp::SvfState first_, second_;
    hba::dsp::TptPostPole1Ladder ladder_;
    hba::dsp::StaggeredFilter5 stagger_;
    hba::dsp::FreqShifterVoice shifter_;
    hba::dsp::VariSlopeFilter vari_;
};

class Engine {
  public:
    void prepare(double sampleRate, int maxBlockSize, int oversamplingFactor = 4);
    void reset() noexcept HBA_NONBLOCKING;

    void setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { curves_ = curves; }
    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { routes_ = routes; }
    void setSceneMatrix(const SceneMatrix& matrix) noexcept HBA_NONBLOCKING { matrix_ = matrix; }

    // Real-time MIDI / expression input (audio thread, nonblocking). The wheel, pressure and slide are modulation
    // sources: they move what the matrix routes them to.
    void noteOn(int note, float velocity, bool allowKeySwitch = false) noexcept HBA_NONBLOCKING;
    void noteOff(int note) noexcept HBA_NONBLOCKING;
    void clearKeySwitch() noexcept HBA_NONBLOCKING { keySwitchScene_ = -1; }
    void pitchBend(float semitones) noexcept HBA_NONBLOCKING { pitchBendSt_ = semitones; }
    void setModWheel(float norm01) noexcept HBA_NONBLOCKING { modWheel_ = std::clamp(norm01, 0.0f, 1.0f); }
    void setTimbre(float norm01) noexcept HBA_NONBLOCKING { timbreCc_ = std::clamp(norm01, 0.0f, 1.0f); }
    void setAftertouch(float norm01) noexcept HBA_NONBLOCKING { aftertouch_ = std::clamp(norm01, 0.0f, 1.0f); }
    void sustain(bool down) noexcept HBA_NONBLOCKING;
    void allNotesOff() noexcept HBA_NONBLOCKING;

    // MPE lower zone. Channel 1 keeps the ordinary keyboard, pedal and expression controls above.
    void memberOn(int channel, int note, float velocity) noexcept HBA_NONBLOCKING;
    void memberOff(int channel, int note, float releaseVelocity = 0.0f) noexcept HBA_NONBLOCKING;
    void memberBend(int channel, float semitones) noexcept HBA_NONBLOCKING;
    void memberPressure(int channel, float amount, int note = -1) noexcept HBA_NONBLOCKING;
    void memberSlide(int channel, float amount) noexcept HBA_NONBLOCKING;
    void memberSustain(int channel, bool down) noexcept HBA_NONBLOCKING;
    void memberReset(int channel) noexcept HBA_NONBLOCKING;
    void memberAllOff(int channel) noexcept HBA_NONBLOCKING;

    int activeNote() const noexcept HBA_NONBLOCKING { return currentNote_; }
    static constexpr double kSilentEnvelope = 1e-6;
    static constexpr double spaceDrainSeconds(double amount) noexcept { return 0.04 + amount * 1.45; }
    // The control tick: sources, routes, the pad and every smoothed target are read every this many samples.
    static constexpr int kControlInterval = 32;

    int latencySamples() const noexcept HBA_NONBLOCKING;
    int oversamplingFactor() const noexcept HBA_NONBLOCKING { return oversamplingFactor_; }

    // Main zero-allocation real-time audio + optional MPE MIDI output block. Bypassed, the engine plays on unheard.
    void process(const Params& params, const Transport& transport, float* outL, float* outR, int numSamples,
                 OutMidiBuffer* mpeOut = nullptr) noexcept HBA_NONBLOCKING;
    // Clears meter/sounding telemetry and emits MPE all-notes-off if any MPE voice is still active.
    void flushBypass(OutMidiBuffer* mpeOut = nullptr) noexcept HBA_NONBLOCKING;

    const TelemetrySnapshot& telemetry() const noexcept HBA_NONBLOCKING { return telemetry_; }

  private:
    struct PartialState {
        double phaseA = 0.0;
        double phaseB = 0.0;
        double phaseSub = 0.0;
    };

    struct MpeVoiceState {
        bool active = false;
        MpePitch pitch{};
        int lastTimbre7 = 64;
        int lastPressure7 = 0;
        std::uint8_t lift = 0;
        std::uint64_t strike = 0;
    };

    struct ModeRenderArgs {
        double sr = 48000.0;
        double invSr = 1.0 / 48000.0;
        double rootMidi = 41.0;
        double curSpiralPos = 0.0;
        double ratioSemi = 12.0;
        SpiralChord spiralChord{};
        double curBellCenter = 320.0;
        double bellWidth = 0.6;
        double detuneRatio = 1.0;
        double width = 0.5;
        double voicePitchCoef = 0.01;
        TimbreKind timbre = TimbreKind::reese;
        double formantRatio = 2.0;
        double foldAmt = 0.2;
        double pw = 0.5;
        bool captureTelemetry = false;
        double bellLog2 = 8.32; // log2(curBellCenter), refreshed with it at control rate
        std::array<double, kVoiceCount> chordRatio{1.0, 1.0, 1.0, 1.0, 1.0}; // 2^(interval / 12) per Spiral voice
    };
    struct Expression {
        float bend = 0, pressure = 0, slide = 0;
        bool pedal = false;
    };
    struct Finger {
        std::uint64_t strike = 0;
        int channel = 0, note = 0;
        bool down = false;
        double velocity = 0, level = 0, pressure = 0, slide = 0, origin = 0;
        double releaseRate = 1;
        int world = -1;
        Expression held{};
        hba::dsp::Smoother pitch;
    };
    struct Keyboard {
        std::array<Expression, 17> channels{};
        std::array<Finger, kVoiceCount> lanes{};
        int anchor = 41;
        double subPhase = 0, strength = 0;
        std::uint64_t serial = 0;
        bool engaged = false;
        bool playing() const noexcept HBA_NONBLOCKING {
            for (const auto& f : lanes)
                if (f.channel != 0)
                    return true;
            return false;
        }
    } fingers_;
    void releasePedalled() noexcept HBA_NONBLOCKING;
    void renderFingers(Mode mode, const ModeRenderArgs& a, double& bodyL, double& bodyR,
                       double& sub) noexcept HBA_NONBLOCKING;
    void renderSpiralSample(const ModeRenderArgs& a, double& sumBodyL, double& sumBodyR, double& sumSub,
                            double& lastEffectiveBellLog2) noexcept HBA_NONBLOCKING;
    void renderCopedentSample(const ModeRenderArgs& a, double& sumBodyL, double& sumBodyR,
                              double& sumSub) noexcept HBA_NONBLOCKING;
    void renderMobiusSample(const ModeRenderArgs& a, double& sumBodyL, double& sumBodyR,
                            double& sumSub) noexcept HBA_NONBLOCKING;
    void emitMpeConfig(OutMidiBuffer& out, int offset, int rangeSt) noexcept HBA_NONBLOCKING;
    void emitMpeAllNotesOff(OutMidiBuffer& out, int offset) noexcept HBA_NONBLOCKING;
    void updateMpeVoices(OutMidiBuffer& out, int offset, const std::array<double, kVoiceCount>& pitches, bool sounding,
                         int rangeSt, double filterNorm) noexcept HBA_NONBLOCKING;
    void render(const Params& params, const Transport& transport, float* outL, float* outR, int numSamples,
                OutMidiBuffer* mpeOut) noexcept HBA_NONBLOCKING;
    void clearHalo() noexcept HBA_NONBLOCKING;
    void openGate() noexcept HBA_NONBLOCKING;
    void openNoteClock() noexcept HBA_NONBLOCKING;
    void primeControl(const Params& params) noexcept HBA_NONBLOCKING;

    double sampleRate_ = 48000.0;
    int oversamplingFactor_ = 4;

    ModCurves curves_ = defaultModCurves();
    ModRoutes routes_ = defaultRoutes();
    SceneMatrix matrix_ = matrixForPack(0);

    // Note / envelope / expression state
    std::array<bool, 128> keysDown_{};
    hba::dsp::NoteStack heldNotes_; // last-note priority
    bool sustainDown_ = false;
    bool gateOpen_ = false;
    int currentNote_ = 41; // F2 default
    int keySwitchScene_ = -1;
    float velocity_ = 0.9f;
    float pitchBendSt_ = 0.0f;
    float modWheel_ = 0.0f;
    float timbreCc_ = 0.5f;
    float aftertouch_ = 0.0f;
    double envLevel_ = 0.0;
    double envUnit_ = 0.0; // the envelope's shape without the velocity: the Amp Env source

    // Notes as the modulators count them: the notes that opened the gate, the samples since the last of them, the
    // note time of its release (-1 while held), a free-running sample count, and the note's random level.
    std::uint32_t noteCounter_ = 0;
    double noteRandom_ = 0.0;
    std::int64_t noteSamples_ = 0;
    double notePpq_ = 0.0; // quarter notes since the note, counted at each sample's tempo
    std::int64_t freeSamples_ = 0;
    hba::core::ModPlayback<Motion> modPlayback_{};
    double releasePpq_ = -1.0;
    bool gateWasOpen_ = false; // a MIDI note or the pad's touch or hold
    std::array<double, kModCount> prevModSends_{};

    // Clocks & smoothers
    double freePpq_ = 0.0;
    std::optional<double> retrigPpq_; // where on the host's line the last note to open the gate began the loop
    double lastTransportPpq_ = 0.0;
    hba::dsp::TransportRun run_;
    double prevLoopCycles_ = 0.0;
    bool hasPrevLoopCycles_ = false;
    double padSpiralOffset_ = 0.0;
    double padMobiusOffset_ = 0.0;
    int mobiusCycleOffset_ = 0;

    hba::dsp::Smoother rootMidiSmooth_;
    hba::dsp::Smoother morphSmooth_;
    hba::dsp::Smoother filterSmooth_;
    hba::dsp::Smoother driveSmooth_;
    hba::dsp::Smoother spaceSmooth_;
    hba::dsp::Smoother subAnchorSmooth_;
    hba::dsp::Smoother subWarmthSmooth_;
    hba::dsp::Smoother bellCenterSmooth_;
    hba::dsp::Smoother outputGainSmooth_;
    hba::dsp::Smoother padActiveSmooth_;
    hba::dsp::Smoother padXSmooth_;
    hba::dsp::Smoother padYSmooth_;
    hba::dsp::Smoother spiralVelSmooth_;
    // Set at each control tick and held across blocks, so the smoother's first samples of a block keep heading for
    // the pad's velocity, not for 1x.
    double targetSpiralVel_ = 1.0;
    hba::dsp::Smoother detuneSmooth_;
    hba::dsp::Smoother widthSmooth_;
    std::array<hba::dsp::Smoother, kVoiceCount> voicePitchSmooth_{};
    std::array<hba::dsp::Ramp, kVoiceCount> voicePitchRamp_{};
    bool voiceRampPrimed_ = false;

    // What each control tick leaves for the samples after it (and the next block's first samples).
    bool controlPrimed_ = false;
    double attackCoef_ = 0.0, releaseCoef_ = 0.0, glideCoef_ = 1.0;
    double attackMsCached_ = -1.0, releaseMsCached_ = -1.0, glideMsCached_ = -1.0;
    double subCutoffCached_ = -1.0;
    hba::dsp::SvfCoefs subSplitCoefs_{}, subWarmthCoefs_{};
    double targetSubAnchor_ = 0.78, targetSubWarmth_ = 0.35, targetDetuneCt_ = 14.0, targetWidth_ = 0.72;
    double targetOutGain_ = 0.7;
    double pulseWidth_ = 0.5;

    // Fixed-size oscillator partial bank: 5 voices × 7 octave copies
    std::array<std::array<PartialState, kOctaveCount>, kVoiceCount> partials_{};

    // Shared HBA DSP stages (all zero-allocation in process)
    hba::dsp::Lr4Highpass bodyHpL_, bodyHpR_;
    hba::dsp::Lr4Lowpass subLp_;
    hba::dsp::SvfState subWarmthLp_;
    hba::dsp::Oversampler oversamplerL_, oversamplerR_;
    hba::dsp::MultiShaperAdaa2 shaperL_, shaperR_;
    FilterChannel filterL_, filterR_;
    hba::dsp::HilbertCoefs hilbertCoefs_{};

    // Upper-band Stereo Ensemble + 4-Tap Hadamard FDN Manifold Reverb (prepared once, zero heap alloc in process)
    static constexpr int kSpaceBufMask = 8191;
    static constexpr int kSpaceBufSize = kSpaceBufMask + 1;
    std::array<double, kSpaceBufSize> spaceBufL_{};
    std::array<double, kSpaceBufSize> spaceBufR_{};
    int spaceWritePos_ = 0;
    int silentTailSamples_ = 0, tailDrainSamples_ = 0;
    double spaceLfo1_ = 0.0;
    double spaceLfo2_ = 0.33;
    double spaceLfo3_ = 0.67;

    static constexpr int kFdnLines = 4;
    std::array<std::vector<double>, kFdnLines> fdnBuf_{};
    std::array<int, kFdnLines> fdnPos_{};
    std::array<int, kFdnLines> fdnDelaySamples_{};
    std::array<double, kFdnLines> fdnLp_{};
    std::array<double, kFdnLines> fdnHp_{};
    std::array<double, kFdnLines> fdnLfo_{0.0, 0.25, 0.50, 0.75};
    bool haloHolds_ = false; // the lines have been written since they were last cleared

    hba::dsp::DcBlocker dcL_, dcR_;
    hba::dsp::Limiter limiter_;

    // MPE output state
    bool mpeConfigured_ = false;
    int lastMpeRangeSt_ = 48;
    int mpeThrottleCounter_ = 0;
    std::array<MpeVoiceState, kVoiceCount> mpeVoices_{};
    bool mpeOffsOwed_ = false; // a reset left notes sent and not yet let go

    TelemetrySnapshot telemetry_{};
};

} // namespace tg
