// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "tf/engine.h"

#include "feedback_delay.h"
#include "fold.h"
#include "harmonic.h"
#include "limiter.h"
#include "squash.h"
#include "tract.h"
#include "voice.h"
#include "voice_core.h"

#include "tf/feel.h"
#include "tf/modulation.h"
#include "tf/modulators.h"
#include "tf/staging.h"
#include "tf/voice_pitch.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/unison.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace tf {

namespace detail {

using namespace dsp;
using namespace hba::dsp;

// Control values are recomputed every 16 oversampled samples and move linearly
// in between; one-pole smoothing at that rate removes steps from automation,
// choices and modulation.
constexpr int kControlPeriodOs = 16;
constexpr double kSmoothSeconds = 0.010;
constexpr double kDelaySmoothSeconds = 0.050;
constexpr double kFoldCrossfadeSeconds = 0.010;
// The second feedback tap reads up to 2 x 4 cycles back: under 1.2 s for MIDI
// note 0 bent down two semitones. Longer periods are clamped to the buffer.
constexpr double kMaxFeedbackDelaySeconds = 1.5;
// The voice path (spec, "Harmonic core"), per oversampled sample:
//   master -> voices A, B (phase-modulated by the master and the feedback)
//   -> each voice through its own tract, fold (at 16x), Reach, Weight, Sculpt
//   -> Width mixes them -> decimation. The sub is the master rotated by Fit.
// The feedback loop is described where it runs, in oversampledSample().
constexpr double kBendRange = 2.0;
constexpr double kMinBpm = 20.0;
constexpr double kMaxBpm = 999.0;
constexpr double kPpqTolerance = 1e-5; // quarters; larger jumps re-anchor the clock
// Gain staging (tf::staging, shared with the interface). Everything works under an
// internal full scale of 1 and Ceiling is an output gain at the very end, so it
// changes the level and nothing else. The growl path, in order:
//   LR4 high-pass at the split -> detail::Squash -> x kGrowlGain -> mid/side
//   -> at 4x, kClipPasses times: soft clipper at a fixed fraction of the
//      growl's own ceiling (staging::kGrowlCeiling), then BW4 high-pass at
//      kPostClipSplitRatio x the split on both channels (the clipper
//      regenerates f0 and 2 f0 from a harmonic growl; the high-pass keeps them
//      out of the sub band but lifts the clipped peaks, which the next pass trims)
//   -> look-ahead true-peak limiter on the growl alone (Limit), slow release:
//      it catches what the clipper and high-pass overshoot, and makes room for
//      a hot sub (staging::growlThreshold: growl x growlLevel + sub peak under
//      the margin), which shows as gain reduction
//   -> x growlLevel (linear), then the sub is added.
// So the clipper is driven by the patch and kGrowlGain alone: Sub, Ceiling and
// Limit never change how hard it works, and Sub is the sub's level. The sub and
// the master tap take the same 4x trip and the limiter's delay and are never
// processed, so nothing the growl does modulates the sub band; a second limiter
// touches the sub only if the sub alone exceeds full scale. The final linked
// soft clip is the safety net: it caps at full scale with Limit on and at +12 dB
// with Limit off, and the Ceiling gain follows it. kGrowlGain sets how hard the
// clipper is driven: lightly on the default patch, hard on a dense one.
// The stack's side voices sit at this level of the centre (their detune is
// tf::stackCents, in voice_pitch.h).
constexpr double kStackSideLevel = 0.85;
// The filter's Drive range, and in the Pre position the Clean low-pass that
// bounds the fold, this many times above Reach.
constexpr double kFilterMaxDriveDb = 24.0;
constexpr double kTopHarmonicRatio = 4.0;
constexpr double kGrowlGain = 2.4;
constexpr double kGrowlLimiterReleaseSeconds = 0.12; // > 3 periods of E1 (41 Hz): no ripple at the note rate
constexpr double kSubHoldSeconds = 0.06;             // > 2 periods of E1
constexpr double kSubReleaseSeconds = 0.25;
// The growl clipper's oversampling (the sub and master tap take the same
// 4x trip + matched 2-pass linear midpoint so latency and phase stay exact).
using ClipTrip = BaseRate4x;
// Two 4x-oversampled growl clipper passes, each followed by a 4th-order
// Butterworth high-pass at 1.10x splitHz (combined LR8: -48 dB/oct, about -77 dB
// at f0 at the default Sub split): close enough to the split to keep the lower
// growl at 3*f0, with the second pass trimming the first high-pass's overshoot
// before the look-ahead limiter.
constexpr std::size_t kClipPasses = 2;
constexpr double kPostClipSplitRatio = 1.10;

// Quality runs the factor it names at every host rate (the next power of two, at most 16).
inline int effectiveOversampling(int requested) {
    int factor = 1;
    while (factor < requested && factor < detail::kMaxOversampling)
        factor *= 2;
    return factor;
}
// The fold's own rate, as a factor of the host rate: 16x at 44.1/48 kHz, 8x at 88.2/96 kHz and 4x
// above (about 768 kHz at every host rate). Where Quality already runs at or above it, the fold runs at
// Quality's rate.
inline int foldTargetFactor(double sampleRate) {
    const int divisor = sampleRate >= 176400.0 ? 4 : sampleRate >= 88200.0 ? 2 : 1;
    return detail::kMaxOversampling / divisor;
}

// Oversampled-domain control values, ramped per oversampled sample.
enum Os : std::size_t {
    incMaster,
    incA,
    incB,
    offA,
    offB,
    pmA,
    pmB,
    fbGain,
    fbDelay,
    fbPeriod,
    width,
    tractAmt,
    driveGain,
    asymOffset,
    warpAmt,
    incLockA,
    incLockB,   // the voices at exactly f0 x ratio: what the feedback loop hears
    subRot,     // the sub's phase against the master, cycles, unwrapped
    subWarmth_, // phase-locked 2nd/3rd sub saturation amount (0..1)
    shapeA,     // each voice's Shape (model-dependent; Sine: the warp)
    shapeB,
    filterResO,   // filter resonance, 0..1
    filterDriveG, // drive gain into the saturated filter types
    filterPost_,  // 0 = filter before Tract and Fold, 1 = after Fold
    topG,         // Pre position: the Clean low-pass two octaves above Reach that bounds the fold
    stackGain0,   // the stack's centre gain, then stackGain0 + j for side voice j
    stackGainLast = stackGain0 + static_cast<std::size_t>(hba::dsp::kMaxUnison) - 1,
    tractPost_, // 0 = Tract pre-Fold, 1 = Tract post-Fold
    reachG,     // Reach low-pass, pre-warped cutoff
    loopG,      // the feedback loop's low-pass, pre-warped cutoff
    weightG,    // Weight one-poles, TPT gain G = g / (1 + g)
    weightDry,
    weightOne,
    weightTwo, // Weight blend, level compensation included
    osCount
};
// Base-rate control values, ramped per base sample.
enum Base : std::size_t {
    subLevel,
    growlLevel,
    midGain,
    sideGain,
    squashAmt,
    ceilingGain,
    limitAmt,
    growlCeiling,
    ampVel,
    baseCount
};

// |H| of the engine's LR4 low-pass (two TPT Butterworth sections) at `hz`:
// 1 / (1 + W^4) with W the pre-warped frequency ratio. Zero at and above
// Nyquist, where the decimator has already removed the sub.
inline double lr4LowpassMagnitude(double hz, double cutoff, double sampleRate) noexcept TF_NONBLOCKING {
    if (hz >= 0.499 * sampleRate)
        return 0.0;
    const double w = std::tan(kPi * std::max(0.0, hz) / sampleRate) / detail::SvfCoefs::prewarp(cutoff, sampleRate);
    const double w2 = w * w;
    return 1.0 / (1.0 + w2 * w2);
}
// Smoothed values that are not modulation destinations (those are smoothed where routes are applied).
enum Sm : std::size_t { filterPosSm, tractPosSm, limitOn, bend, smCount };
// Smoothed sources: the controllers, Random, and the macros.
enum SrcSm : std::size_t { wheelSm, pressureSm, slideSm, randomSm, macroSm0, srcSmCount = macroSm0 + kMacroCount };

} // namespace detail

struct Engine::Impl {
    using ClipTrip = detail::ClipTrip;
    // Configuration, fixed by prepare().
    double fs = 48000.0;
    double fo = 192000.0;
    int factor = 4;
    int controlBase = 4; // base samples per control period
    int controlOs = 16;  // oversampled samples per control period
    int decimatorDelay = 0;
    double decimatorDelayExact = 0.0;
    double tickCoef = 1.0, delayTickCoef = 1.0;
    std::array<double, detail::kVowelCount> vowelComp{};

    // Oversampled domain. Voice A runs through channel A's tract, fold, Reach
    // and Weight, voice B through channel B's; Width mixes them after that.
    detail::Decimator decSub, decL, decR;
    detail::LocalOversampler localSub, localA, localB; // around the fold; the sub gets the same delay
    // Around the growl clipper (4x HIIR + pass-0 ADAA1 + pass-1 linked trim); the sub and master tap take the same
    // trip.
    ClipTrip clip2xL, clip2xR, clip2xSub, clip2xMaster;
    detail::GrowlClipAdaa growlClipAdaa;
    double subClipHalfDelay = 0.0, masterClipHalfDelay = 0.0;
    std::array<float, detail::kMaxOversampling> bufSub{}, bufL{}, bufR{}, bufLocal{};
    detail::FeedbackDelay feedback;
    detail::DcBlocker feedbackDc;
    detail::ReachFilter feedbackLp; // the loop's 24 dB/oct low-pass at min(reach, 8) x f0
    detail::TractCoefs tractCoefs;
    detail::TractChannel tractA, tractB;
    detail::TractChannel tractPostA, tractPostB;
    detail::Folder foldA, foldB;
    float subFoldDelay = 0.0f;
    // The filter (spec, "Revision 2, pass 1") at Reach, in either position, and in
    // the Pre position the Clean low-pass above it that bounds the fold.
    detail::VoiceFilter filterPreA, filterPreB, filterPostA, filterPostB;
    detail::ReachFilter topA, topB;
    FilterType filterFrom = FilterType::clean, filterTo = FilterType::clean;
    double filterMix = 1.0;
    bool preActive = false, topActive = false; // the Pre filters and the bounding low-pass ran last sample
    // Each voice's stack: the side voices' phases (cycles; [0] unused, the centre
    // is phaseA / phaseB), every stack voice's last phase for PolyBLEP, and the
    // model with its crossfade.
    struct VoiceStack {
        std::array<double, hba::dsp::kMaxUnison> phase{};
        std::array<double, hba::dsp::kMaxUnison> lastT{};
        std::array<bool, hba::dsp::kMaxUnison> live{}; // lastT holds last sample's phase
        VoiceModel from = VoiceModel::sine, to = VoiceModel::sine;
        double mix = 1.0;
        detail::ModelShape shape{};
    };
    VoiceStack stackA, stackB;
    // Per side voice: increment multiplier (cents) and offset (Beat lock, cycles per sample).
    std::array<double, hba::dsp::kMaxUnison> stackMul{}, stackAdd{};
    std::size_t stackEnd = 1; // one past the last side voice with any gain
    detail::WeightFilter weightA, weightB;
    detail::SculptCoefs sculptCoefsA, sculptCoefsB;
    std::array<detail::SculptChannel, 2> sculptA{}, sculptB{};
    int sculptSlot = 0;
    SculptMode sculptModeCur = SculptMode::bell;
    SculptMode sculptModePrev = SculptMode::bell;
    double sculptXfadeMix = 1.0;
    double phaseMaster = 0.0, phaseA = 0.0, phaseB = 0.0;
    double phaseLockA = 0.0, phaseLockB = 0.0;
    FoldType foldFrom = FoldType::fold, foldTo = FoldType::fold;
    double foldMix = 1.0, foldMixStep = 1.0;
    std::array<detail::Ramp, detail::osCount> os{};

    // Base rate.
    detail::Lr4Highpass growlHpL, growlHpR;
    detail::Lr4Highpass sideHp, sideHpPost;
    // After each pass of the growl clipper, at the clipper's 4x rate, per channel.
    std::array<std::array<hba::dsp::Bw4Highpass, 2>, detail::kClipPasses> postClipHp{};
    detail::Lr4Allpass midAp, midApPost;
    detail::Lr4Lowpass subLp;
    detail::SvfCoefs cSub, cXover, cXoverClip;
    detail::Bw4Coefs cSubClip;
    detail::Squash squash;
    detail::Limiter limiter;           // on the growl
    detail::Limiter subLimiter;        // on the sub, idle unless the sub alone exceeds the ceiling
    detail::MovingMinimum subPeakHold; // of -|sub|: a moving maximum
    double subEnvelope = 0.0, subEnvelopeRelease = 1.0;
    std::array<detail::Ramp, detail::baseCount> base{};

    // Control.
    std::array<detail::Smoother, detail::smCount> smooth{};
    // Modulation: each destination's base value smoothed in its domain (tf::modDomain), each modulator's
    // send and the controller sources smoothed, and every parameter as played (`eff`, in the engine's
    // units: wrapping destinations unwrapped).
    std::array<detail::Smoother, kModDestCount> destSmooth{};
    std::array<detail::Smoother, kModCount> modSmooth{};
    std::array<detail::Smoother, detail::srcSmCount> sourceSmooth{};
    std::array<double, kParamCount> eff{};
    bool effPrimed = false;
    ModRoutes routes{}; // none until setRoutes(): the parameters play as set
    ModCurves modCurves = defaultModCurves();
    ModulationState ui{};
    std::array<double, 4> envelopeSet{}; // the amp envelope's attack, decay, sustain and release as last set
    std::array<detail::Smoother, kFormantCount * 3 + 1> formantSmooth{};
    detail::Smoother cycleSmooth;                                             // feedback delay in cycles of the note
    std::array<detail::Smoother, detail::kSculptMaxBands> sculptGainSmooth{}; // dB, per band
    int countdown = 0;
    bool snapNext = true;

    // Notes and gate.
    detail::NoteStack notes;
    detail::NoteStack physicalNotes;
    bool sustainDown = false;
    detail::Glide glide;
    detail::Gate gate;
    detail::PitchPunch punch;
    detail::DelayLine<double> gateDelay;
    int pendingNote = -1;
    double pendingVelocity = 1.0;
    double noteVelocity = 1.0;
    double bendTarget = 0.0;
    double bendRange = detail::kBendRange;
    double wheelTarget = 0.0;
    double slideTarget = 0.0; // -1..1
    double pressureTarget = 0.0;
    // Random's level for this note, and the seed Drift takes in the modes that restart on notes: both from
    // the note and how many notes came before it, so a render repeats exactly.
    std::uint32_t noteCount = 0, noteSeed = 0;
    double noteRandom = 0.0;
    long long releasedAt = -1; // samples from the note's start to its release, -1 while it is held
    double glideMs = spec(ParamId::glide).def;
    bool phaseResetOn = true;
    bool beatLockOn = false;
    PlayMode playModeCur = PlayMode::legato;
    GlideMode glideModeCur = GlideMode::legato;
    int octaveSt = 0;
    bool hasPlayedNote = false;

    // Clock.
    bool wasPlaying = false;
    double anchorPpq = 0.0, anchorBpm = 0.0;
    long long sinceAnchor = 0, sinceNoteStart = 0, freeSamples = 0;
    double qps = 0.0; // quarters per base sample
    bool playing = false;

    // Idle.
    bool idle = true;
    int silentCount = 0;

    // Interface state.
    float hz = 0.0f;
    float grDb = 0.0f;
    float clipDb = 0.0f, clipMeanDb = 0.0f; // growl clipper over the last block
    float squashMakeupDb = 0.0f;             // Squash's make-up gain after the last block
    double clipMaxDb = 0.0, clipSumDb = 0.0;
    double uiPpq = 0.0;     // the modulators' clock, host position or free-running
    double uiNotePpq = 0.0; // note-relative clock for Retrig and Envelope
    double uiFreeSec = 0.0; // monotonic elapsed seconds for Free
    double uiNoteSec = 0.0; // note-relative elapsed seconds for Free R

    void prepare(double sampleRate, int oversampling);
    static double measureClipTripDelay();
    static double measureDecimatorDelay(int factor, int foldTargetRate);
    void resetDsp() noexcept TF_NONBLOCKING;
    void reset() noexcept TF_NONBLOCKING;
    int latency() const noexcept TF_NONBLOCKING { return decimatorDelay + limiter.latency(); }

    void wake() noexcept TF_NONBLOCKING;
    void startNote(int note, double velocity) noexcept TF_NONBLOCKING;
    void beginNote(int note, double velocity) noexcept TF_NONBLOCKING;
    void noteOn(int note, float velocity = 1.0f) noexcept TF_NONBLOCKING;
    void noteOff(int note) noexcept TF_NONBLOCKING;
    void sustain(bool down) noexcept TF_NONBLOCKING;
    void allNotesOff() noexcept TF_NONBLOCKING;
    void release() noexcept TF_NONBLOCKING;

    double sm(detail::Sm id) const noexcept TF_NONBLOCKING { return smooth[id].value(); }
    // A parameter as played: smoothed, with the routes applied.
    double e(ParamId id) const noexcept TF_NONBLOCKING { return eff[static_cast<std::size_t>(id)]; }
    void pitchIncrements(double& master, double& a, double& b) const noexcept TF_NONBLOCKING;
    void retargetPitchNow() noexcept TF_NONBLOCKING;
    double modPpqAhead(long long samplesAhead) const noexcept TF_NONBLOCKING;
    double notePpqAhead(long long samplesAhead) const noexcept TF_NONBLOCKING;
    double freeSecAhead(long long samplesAhead) const noexcept TF_NONBLOCKING;
    double noteSecAhead(long long samplesAhead) const noexcept TF_NONBLOCKING;
    // One control period of modulation, the one path every modulated value takes: the sources (the
    // modulators through tf::modConfigs, the same definition the interface draws), the routes summed per
    // destination, each destination's smoothed base moved by its sum (tf::fromModDomain) into `eff`, and
    // the interface's copy. It runs the same way while the DSP sleeps.
    void modTick(const Params& p, double c, bool snap) noexcept TF_NONBLOCKING;
    void updateSculptTargets(const Params& p, double f0, double first, double widthVal, double c,
                             bool snap) noexcept TF_NONBLOCKING;
    void controlTick(const Params& p) noexcept TF_NONBLOCKING;
    double anchorBpmOrCurrent() const noexcept TF_NONBLOCKING { return qps * 60.0 * fs; }

    double renderVoice(VoiceStack& v, double shape, double phi, double phiLock, double mod, double inc,
                       double offset) noexcept TF_NONBLOCKING;
    void resetStacks() noexcept TF_NONBLOCKING;
    void oversampledSample(int j) noexcept TF_NONBLOCKING;
    void goIdle() noexcept TF_NONBLOCKING;
    void updateClock(const Transport& t) noexcept TF_NONBLOCKING;
    void process(const Params& p, const Transport& transport, float* left, float* right, int numSamples,
                 Taps taps) noexcept TF_NONBLOCKING;
};

} // namespace tf
