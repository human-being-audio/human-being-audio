// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "hba/dsp/nonblocking.h"

#include "engine/CutProcedures.h"
#include "engine/Effects.h"
#include "engine/ImpactEffects.h"
#include "engine/BreakFeel.h"
#include "engine/FeelGrid.h"
#include "engine/Fracture.h"
#include "engine/FrequencyEffects.h"
#include "engine/RouteRack.h"
#include "engine/LivePlayer.h"
#include "engine/AttackCandidates.h"
#include "engine/PhrasePlanner.h"
#include "engine/PrintEffects.h"

#include <lc/slice_envelope.h>
#include <lc/telemetry.h>

#include <cstdint>
#include <limits>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace livecut::engine
{

class PerformanceReader;

struct Timing
{
    double bpm = 120.0;
    double beatsPerBar = 4.0; // quarter notes per bar: 4 * numerator / denominator
};

// The host's musical position at the first sample of a buffer.
struct Position
{
    std::int64_t bar = 0;
    double beatsIntoBar = 0.0; // quarter notes since that bar began
};

// Cuts a live stereo signal in time with the host. Phrases start on bar lines
// and last a whole number of bars; each block within a phrase is chosen by the
// active cut procedure and played by a LivePlayer.
class Cutter
{
public:
    // Cuts never last longer than a bar, so the recording buffer holds a bar
    // this long. Slower bars are passed through untouched.
    static constexpr double maxBarSeconds = 8.0;

    Cutter();
    ~Cutter();

    // Allocates everything the cutter needs. Call before processing, never on the audio thread.
    void prepare (double sampleRate, std::int64_t latencyFrames = 0);

    // Mode and seed changes land on the next beat; grid changes land on the next bar line.
    void setProcedure (Procedure procedure);
    void setUnitsPerBar (int unitsPerBar);

    // Requests are consumed at the start of the next rendered sample.
    // Idle passes input through; leaving idle resumes on a unit boundary.
    void setIdle (bool idle);
    // While cutting, restart on the next boundary of the current subdivision.
    void restartAtNextUnit();

    // Takes effect from the next block.
    void setParameters (const CutParameters& parameters);

    // Take effect from the next block.
    void setCrusher (const CrusherParameters& parameters);
    void setComb (const CombParameters& parameters);
    void setImpact (const ImpactParameters& parameters);
    void setPerformance(const Performance& value) noexcept HBA_NONBLOCKING { performanceParams = value; }
    void setPrint(const PrintParameters& value) noexcept HBA_NONBLOCKING { printEffects.setParameters(value); }
    void setFracture (const FractureParameters& parameters);
    void setFrequency (const FrequencyParameters& parameters);
    void setResonator (const ResonatorParameters& parameters);
    void setEffectRoute (EffectRoute route);

    // Take effect from the next phrase (the accent, under block-time modulation, from the next block).
    void setSeed (std::uint32_t seed);
    void setSwing (double percent);
    void setAccent (float amount);

    // From the next bar line. How far the cuts move from Swing's grid to the break's own timing, and how loose their
    // timing and level are.
    void setGroove(double amount) noexcept HBA_NONBLOCKING { groove = amount; }
    void setHumanise(double amount) noexcept HBA_NONBLOCKING { humaniseAmount = amount; }
    const lc::BreakTiming& breakTiming() const noexcept HBA_NONBLOCKING { return breakFeel.timing(); }

    struct TransformParameters { bool attackAlign = false; double thresholdDb = 6.0, reverseChance = 0.0; };
    struct TransportBounds { std::uint64_t epoch; std::int64_t first; std::optional<std::int64_t> end; };
    struct SourceContext
    {
        virtual ~SourceContext() = default;
        // Queried at planning/activation, never cached across future input epochs.
        virtual std::optional<TransportBounds>
        sourceBoundsAt(std::int64_t renderFrame) const noexcept HBA_NONBLOCKING = 0;
    };
    void setTransforms (TransformParameters);

    // What a block of cuts plays, read once as it is planned: the procedures' settings and every per-cut effect.
    struct CutSideSettings {
        Performance performance;
        CutParameters cut;
        CrusherParameters crusher; // its ranges (whether it is on stays setCrusher's, ramped per sample)
        CombParameters comb;       // its type, feedback and delays (whether it is on stays setComb's)
        ImpactParameters impact;
        FractureParameters fracture; // all but the reader, whose family stays setFracture's
        FrequencyParameters frequency;
        ResonatorParameters resonator;
        TransformParameters transform; // Studio's attack align and reverse
        float accent = 0.0f;           // the accent its cuts take
        double swing = 50.0;           // a phrase's swing, in percent, read at its start
        double groove = 0.0;           // a bar's, read at its start
        double humanise = 0.0;         // a bar's for its timing, a block's for its level
    };
    // Where a block of cuts is planned.
    struct BlockPlanPoint {
        std::int64_t phraseBar = 0;    // the host bar the phrase starts on
        double startUnits = 0.0;       // the block's start, units into the phrase, before swing
        double phraseStartUnits = 0.0; // where the phrase's first block starts (a phrase begun mid-bar)
        int phraseBars = 0;            // the phrase's length; 0 when asked at its start, for its length
        int unitsPerBar = 8;
        double beatsPerBar = 4.0; // quarter notes a bar
        double bpm = 120.0;       // the tempo it is planned at
        std::int64_t frame = 0;   // the render frame it is planned on
        bool phraseStart = false; // asked as the phrase starts, for its length (then again for its first block)

        // Its place on the host's timeline: the bar it starts in and its beat in that bar, before swing.
        std::int64_t bar() const noexcept HBA_NONBLOCKING {
            return phraseBar + static_cast<std::int64_t>(std::floor(startUnits / unitsPerBar));
        }
        double beat() const noexcept HBA_NONBLOCKING {
            return (startUnits - std::floor(startUnits / unitsPerBar) * unitsPerBar) * beatsPerBar / unitsPerBar;
        }
    };
    // Block-time modulation: asked as each phrase starts (for its length) and as each block is planned, for the
    // cut-side settings at that block's own position. Its answers replace setParameters', setCrusher's ranges,
    // setComb's, setImpact's, setFracture's (all but the family), setFrequency's, setResonator's and
    // setTransforms' for that block. Structural choices (procedure, grid, swing, the reader's family, the seed) keep
    // their setters. Called on the audio thread: it must not allocate or wait.
    struct BlockSettingsSource {
        virtual ~BlockSettingsSource() = default;
        virtual CutSideSettings at(const BlockPlanPoint&) noexcept HBA_NONBLOCKING = 0;
    };
    // Null (the default) plays the setters' values.
    void setBlockSettingsSource(BlockSettingsSource* source) noexcept { blockSettings = source; }

    // The current phrase as planned (lc/telemetry.h): every block planned so far, queued ones included, and every
    // cut, flagged started once it has played its first frame. Its startPpq is left to the caller (the Cutter
    // counts bars, not quarter notes). No phrase (bars 0) while nothing is being cut.
    void reportPhrase(lc::PhraseReport&) const noexcept HBA_NONBLOCKING;
    // At phraseStarted the reader's diagnostics still describe the previous cut.
    std::uint8_t phraseProcedure() const noexcept HBA_NONBLOCKING;
    // Changes whenever the phrase restarts or a block is planned.
    std::uint32_t reportSerial() const noexcept HBA_NONBLOCKING;
    // Counts the phrases started since prepare().
    std::uint32_t phraseNumber() const noexcept HBA_NONBLOCKING { return phraseIdentity; }
    // What the current phrase took over from the one before (for forecastPhrase).
    PhraseCarry phraseCarry() const noexcept HBA_NONBLOCKING { return carry; }
    // The units into the current phrase of the next sample to render, before swing (within a render context).
    double renderPhrasePosition() const noexcept HBA_NONBLOCKING;
    // The same at the end of the last render context, before swing (positionInPhrase() is after swing).
    double logicalPositionInPhrase() const noexcept HBA_NONBLOCKING { return logicalPhrasePosition; }

    // The cuts as they actually started, newest last: where each played its first frame, where its read began,
    // how it read and at what gain. For truth tests and diagnostics.
    struct PlayedCut {
        std::int64_t outputFrame = 0; // the render frame of its first sample
        std::int64_t sourceFrame = 0; // the input frame its read begins at (its block's start unless transformed)
        double rate = 1.0;            // its read speed
        bool reversed = false;
        // Its gain: left out = ll * L + rl * R, right out = lr * L + rr * R (pan and amp, the accent included).
        float ll = 1.0f, lr = 0.0f, rl = 0.0f, rr = 1.0f;
        int gateFrames = 0; // the frames that sound
        int frames = 0;     // until the next cut starts, as laid out when it started
        std::int64_t phraseBar = 0;
        double blockStart = 0.0; // its block's start, units into the phrase
        double start = 0.0;      // its own place as planned, units into the phrase, before swing
        std::uint16_t cut = 0;   // its index in its block
    };
    static constexpr std::size_t playedCutCapacity = 1024;
    // How many cuts have started since prepare(); the last playedCutCapacity of them are kept.
    std::uint64_t playedCutCount() const noexcept HBA_NONBLOCKING { return playedTotal; }
    // The frame just rendered; LivePlayer may already have advanced to its successor.
    lc::SliceCursor sliceCursor() const noexcept HBA_NONBLOCKING { return cursor; }
    // The n-th cut to start (0 the first since prepare()), if it is still kept.
    std::optional<PlayedCut> playedCut(std::uint64_t n) const noexcept HBA_NONBLOCKING;
    void setTransformSource (const OnsetDetector& detector, const SourceContext& source)
    { onsetDetector = &detector; sourceContext = &source; }
    enum class TransformReason { off, awaitingCut, searchPending, noAttack, sourceIncomplete, tooLong,
                                 sourceLost, applied, eligibleForward, silentCut, analysisError };
    struct TransformStats
    {
        std::uint64_t eligible = 0, attackAligned = 0, reversed = 0, ineligible = 0;
        std::int64_t lastSourceStart = -1;
        TransformReason reason = TransformReason::off;
    };
    const TransformStats& transformStats() const { return transforms; }

    void setFadeMilliseconds (double milliseconds);
    void setSliceEnvelope(const lc::SliceEnvelope& envelope) noexcept HBA_NONBLOCKING;

    // Forgets the current phrase. Until the next unit boundary the input
    // passes through; cutting then resumes in the current bar.
    void reset() noexcept HBA_NONBLOCKING;
    // Drops render/planner state and a pending restart, preserving raw history and idle.
    void resetRendering() noexcept HBA_NONBLOCKING;

    // Synchronous sample events; implementations must never allocate or wait.
    // phraseStarted precedes that phrase's first output sample. fullStart is
    // false for the initial partial phrase after a mid-bar start/seek.
    struct Observer
    {
        virtual ~Observer() = default;
        virtual void barStarted(int, std::int64_t) noexcept HBA_NONBLOCKING {}
        virtual void discontinuity(int sampleOffset) noexcept HBA_NONBLOCKING = 0;
        // Exclusive end, including numSamples when a phrase ends exactly at
        // the host buffer boundary. Does not generate the next phrase's cuts.
        virtual void phraseCompleted(int sampleOffset) noexcept HBA_NONBLOCKING = 0;
        virtual void phraseStarted(int sampleOffset, bool fullStart) noexcept HBA_NONBLOCKING = 0;
        virtual void beforeEffects(float&, float&) noexcept HBA_NONBLOCKING {}
        virtual void processOutput(int sampleOffset, float dryLeft, float dryRight, float& left,
                                   float& right) noexcept HBA_NONBLOCKING = 0;
    };

    // Cuts a stereo buffer in place. `position` is the host's position at its first sample. While the host loops toward
    // its loop's end, `beatsToLoopEnd` is how many quarter notes on from `position` the end lies. The end is exclusive:
    // the host wraps before the end's own place comes, so nothing placed at or past it starts.
    void process(float* left, float* right, int numSamples, const Timing& timing, const Position& position,
                 Observer* observer = nullptr,
                 std::optional<double> beatsToLoopEnd = std::nullopt) noexcept HBA_NONBLOCKING;

    // One physical input clock, independent of the renderer's original contexts.
    bool ingestInputFrame(std::int64_t frame, StereoFrame raw) noexcept HBA_NONBLOCKING;
    std::int64_t nextInputFrame() const noexcept HBA_NONBLOCKING { return livePlayer.sourceForNextFrame().firstFrame; }
    std::optional<StereoFrame> rawInputFrame(std::int64_t frame) const noexcept HBA_NONBLOCKING {
        return livePlayer.rawFrame(frame);
    }
    // A context is an ORIGINAL host segment, possibly split over output buffers; `beatsToLoopEnd` as process's.
    // `step` is how far its place lies from where the last one ended though the host plays on, as a tempo that moved
    // inside that one leaves it: the phrase goes on from there. Any other distance is a jump.
    void beginRenderContext(const Timing&, const Position&, std::int64_t firstFrame, int sampleOffset, Observer*,
                            std::optional<double> beatsToLoopEnd = std::nullopt,
                            double step = 0.0) noexcept HBA_NONBLOCKING;
    void renderOne(std::int64_t frame, float& left, float& right, int sampleOffset, Observer*) noexcept HBA_NONBLOCKING;
    void endRenderContext(int sampleOffset, Observer*) noexcept HBA_NONBLOCKING;

    // Next sample's position, including a pending bar wrap; valid within a render context.
    Position renderPosition() const noexcept HBA_NONBLOCKING;

    bool isCutting() const { return cutting && hasActivePlan; }
    bool isTimingSupported() const { return timingSupported; }
    Procedure activeProcedure() const { return procedure; }
    int activeUnitsPerBar() const { return unitsPerBar; }
    std::uint32_t activeSeed() const noexcept HBA_NONBLOCKING { return seed; }
    std::int64_t phraseStartBar() const { return phraseBar; }
    double blockStartUnits() const { return hasActivePlan ? activePlan.start : blockStart; } // within the phrase
    double blockEndUnits() const { return hasActivePlan ? activePlan.planned.end : blockEnd; }
    int phraseBarCount() const { return phraseBars; }
    double positionInPhrase() const { return phrasePosition; } // units, at the end of the last buffer
    std::span<const Cut> currentCuts() const { return { activePlan.cuts.data(), hasActivePlan ? activePlan.count : 0 }; }
    SourceRegion activeSourceRegion() const { return activePlan.source; }
    std::size_t maximumQueuedPlans() const { return maximumQueued; }
    enum class Error { none, planOverflow, sourceUnavailable, renderDiscontinuity };
    Error error() const { return processingError; }
    const LivePlayer& player() const { return livePlayer; }
    const BitCrusher& crusher() const { return bitCrusher; }
    const Comb& comb() const { return combFilter; }
    const ImpactEffects& impact() const { return routeRack.impact(); }
    const FractureDiagnostics& fractureDiagnostics() const { return fractureReader.diagnostics(); }
    // The pad's Loops: the phrase's loop. Frames are -1 until captured and read.
    struct LoopDiagnostics
    {
        std::int64_t captureFrame = -1; // the first frame of the pass it captured
        std::int64_t readFrame = -1;    // where every replay of the phrase reads from
        std::array<float, 4> gains { 1.0f, 1.0f, 1.0f, 1.0f }; // the whole loop, its half, quarter and eighth
        bool snapped = false;           // the read frame came from a hit, not the grid
    };
    const LoopDiagnostics& loopDiagnostics() const { return loop; }
    // The most frames of history the level hold has read while rendering one frame.
    std::int64_t loopHoldMostReads() const { return holdMostReads; }
    const Resonator& resonator() const { return routeRack.resonator(); }
    const RouteRack::Diagnostics& routeDiagnostics() const { return routeRack.diagnostics(); }

  private:
    double samplesPerUnit(const Timing& timing) const noexcept HBA_NONBLOCKING;
    void startPhrase(std::int64_t bar, int unitsIntoBar, const Timing& timing,
                     bool allowGridChange = true) noexcept HBA_NONBLOCKING;
    void planBlock(const Timing& timing) noexcept HBA_NONBLOCKING;
    void activatePlans(std::int64_t bar, double beats, double halfSample,
                       const Timing& timing) noexcept HBA_NONBLOCKING;
    void renderSwung(float& left, float& right, std::int64_t bar, double beats, double beatsPerSample, double reach,
                     const Timing& timing, std::int64_t renderedExclusiveEnd) noexcept HBA_NONBLOCKING;
    // Quarter notes from `bar` and `beats` to the host's loop end; infinite while it isn't looping toward one.
    double beatsToLoopEnd(std::int64_t bar, double beats) const noexcept HBA_NONBLOCKING;
    // Where a block `startUnits` into this phrase is planned.
    BlockPlanPoint planPoint(double startUnits, const Timing& timing) const noexcept HBA_NONBLOCKING;
    // Lays the grid out for this bar of the phrase, from the swing and seed in force and the groove and humanise at
    // its start.
    void layGrid(std::int64_t bar, double beats, const Timing& timing) noexcept HBA_NONBLOCKING;
    // Tells the reader where Flip may lay its drums in the beat about to play, from Groove and Humanise.
    void feelBeat() noexcept HBA_NONBLOCKING;
    // The block playing, laid out in samples again from the host's place.
    void retimeBlock(std::int64_t bar, double beats, const Timing& timing) noexcept HBA_NONBLOCKING;
    double physicalDistance(double phraseUnits, std::int64_t bar, double beats,
                            const Timing& timing) const noexcept HBA_NONBLOCKING;
    void startEffectsCut() noexcept HBA_NONBLOCKING;
    void startImpactCut() noexcept HBA_NONBLOCKING;
    void startFractureCut(std::int64_t frame) noexcept HBA_NONBLOCKING;
    void renderSource(std::int64_t frame, float& left, float& right, bool advanceBySamples) noexcept HBA_NONBLOCKING;
    void selectTransform(std::int64_t renderFrame) noexcept HBA_NONBLOCKING;
    void renderPerformance(float& left, float& right, std::int64_t bar, double beats) noexcept HBA_NONBLOCKING;
    void reportFlip() noexcept HBA_NONBLOCKING;
    void noteCutStart(std::int64_t frame) noexcept HBA_NONBLOCKING;
    void applyStructuralChanges(bool allowGridChange = true) noexcept HBA_NONBLOCKING;
    void changeGrid(int barsIntoPhrase) noexcept HBA_NONBLOCKING;
    void drop(int sampleOffset, Observer* observer) noexcept HBA_NONBLOCKING;
    std::optional<LivePlayer::Tail> rushSound(std::int64_t frame) const noexcept HBA_NONBLOCKING;
    void captureOutgoingTail(std::int64_t frame, int minCrossfadeFrames) noexcept HBA_NONBLOCKING;
    void mixSpliceTail(float& left, float& right) noexcept HBA_NONBLOCKING;
    void mixTail(std::optional<LivePlayer::Tail>& tail, int& age, int frames, float& left,
                 float& right) noexcept HBA_NONBLOCKING;

    struct BlockPlan {
        PlannedBlock planned;
        std::array<Cut, maxCutsPerBlock> cuts{};
        std::size_t count = 0;
        SourceRegion source{};
        std::int64_t phraseBar = 0, activationBar = 0;
        double activationBeat = 0.0, start = 0.0;
        double beatsPerBar = 4.0; // the meter its activation beat was placed in
        int unitsPerBar = 8;
        std::array<double, 6> effects{};
        CombParameters comb;
        ImpactParameters impact;
        FractureParameters fracture;
        FrequencyParameters frequency;
        ResonatorParameters resonator;
        TransformParameters transform;
        AttackCandidates attacks;
        std::uint64_t transportEpoch = 0;
        std::uint64_t firstCutOrdinal = 0;
        std::uint32_t transformSeed = 1;
        std::uint32_t impactSeed = 1;
        double humanise = 0;
        bool rush = false;  // the pad's Rush: counts elapsed time exactly, and plays the input once its cuts run out
        bool loops = false; // the pad's Loops: the same, and its replays read the phrase's loop
        double loopIntoPass = -1.0;     // a Loops track block: units into its pass; -1 for any other block
        double loopPass = 0.0;          // a Loops track block: its pass's length in units
        std::uint32_t reportPhrase = 0; // the phrase report it was logged in, and where
        int reportBlock = -1, reportFirstCut = 0, reportCuts = 0;
    };
    // Rush's and Loops' plans: the track is the input, and their joins crossfade.
  static bool seamless(const BlockPlan& plan) noexcept HBA_NONBLOCKING { return plan.rush || plan.loops; }
  static bool loopsReplay(const BlockPlan& plan) noexcept HBA_NONBLOCKING {
      return plan.loops && plan.count > 0 && plan.cuts[0].loopLevel > 0;
  }
  void startLoopsBlock(const Timing& timing) noexcept HBA_NONBLOCKING;
  void snapLoop(const Timing& timing, std::int64_t frame) noexcept HBA_NONBLOCKING;
  void sumLoopHold(std::int64_t frame, std::int64_t most) noexcept HBA_NONBLOCKING;
  double loopHoldSumTo(std::int64_t length, std::int64_t frame) noexcept HBA_NONBLOCKING;
  void trackQuarters(std::int64_t frame, std::int64_t bar, double beats, double halfSample, double beatsPerSample,
                     double beatsPerBar) noexcept HBA_NONBLOCKING;
  static bool reached(double boundary, double beats, double halfSample, bool tie) noexcept HBA_NONBLOCKING;
  // Swing delays <=1/4 beat and Humanise <=.045 more. For >=1-beat bars at most eight
  // 1/32-bar block starts plus a boundary/recovery plan await activation.
  // Sub-quarter bars are straight; SQPusher fills are >=1/8 beat and Bounce
  // adds at most one fractional recovery. Sixteen slots include that guard.
  std::array<BlockPlan, 16> plans;
  BlockPlan activePlan;
  std::size_t queueHead = 0, queued = 0, maximumQueued = 0;
  bool hasActivePlan = false;
  // The active block has played through a meter change, so its count of units no longer matches the host's place
  // (mid-bar, a unit changes length): it carries on from its own count until the next block replaces it.
  bool blockOutlivedMeter = false;
  std::uint64_t activations = 0; // blocks activated since prepare()
  SourceRegion planningSource{};
  TransformParameters transformParameters;
  TransformStats transforms;
  const OnsetDetector* onsetDetector = nullptr;
  const SourceContext* sourceContext = nullptr;
  Error processingError = Error::none;
  double swing = 50.0, pendingSwing = 50.0;
  double groove = 0, humaniseAmount = 0;
  BreakFeel breakFeel;
  FeelGrid grid;
  float accent = 0.0f;
  bool emittedBar = false;
  bool barLinePassed = false; // this context's place lies past a bar line the last one ended before
  std::int64_t lastEmittedBar = 0;

  double sampleRate = 48000.0;
  PhrasePlanner planner; // the procedures, the phrase's random draws and its ordinals
  LivePlayer livePlayer;
  BitCrusher bitCrusher;
  Comb combFilter;
  FractureReader fractureReader;
  PrintEffects printEffects;
  std::unique_ptr<PerformanceReader> performanceReader;
  Performance performanceParams;
  int performanceAge = 0, performanceFrames = 0, performanceGate = 0;
  unsigned reportedFlips = 0;
  lc::SliceCursor cursor;
  int closedGate = -1;
  LivePlayer::Envelope fractureEnvelope;
  bool performing = false;
  RouteRack routeRack;
  CutParameters params;
  CrusherParameters crusherParams;
  CombParameters combParams;
  ImpactParameters impactParams;
  FractureParameters fractureParams;
  FrequencyParameters frequencyParams;
  ResonatorParameters resonatorParams;
  EffectRoute pendingEffectRoute = EffectRoute::impactResonatorFrequency;
  FractureProcedure fractureProcedure = FractureProcedure::classic;
  BlockSettingsSource* blockSettings = nullptr;
  CutSideSettings planSide; // what blockSettings answered for the block being planned
  // The phrase as planned, for reportPhrase, and what it took over from the phrase before.
  std::unique_ptr<lc::PhraseReport> phraseLog; // allocated as the Cutter is made
  std::uint32_t phraseIdentity = 0;            // counts phrases, so a plan knows its report
  PhraseCarry carry;
  double phraseStartUnits = 0.0;
  double loopSourceUnits = 0.0; // the pad's Loops: where the phrase's replays read, units into the phrase
  // The cut whose source a transform moved, as it starts, and the cuts as they started.
  std::uint64_t transformedActivation = 0;
  std::size_t transformedCut = static_cast<std::size_t>(-1);
  std::int64_t transformedSource = 0;
  bool transformedReversed = false;
  std::uint64_t notedActivation = 0;
  std::size_t notedCut = static_cast<std::size_t>(-1);
  std::unique_ptr<std::array<PlayedCut, playedCutCapacity>> playedCuts;
  std::uint64_t playedTotal = 0;
  double logicalPhrasePosition = 0.0;
  std::optional<TapeTail> tapeTail;  // the pad's Tape: a motion cut off by a restart, fading out
  std::optional<TapeTail> tapeRunOn; // the pad's Tape: the last motion, running on to the next block
  // The pad's Tape: the frame of the last rendered sample if it was a stop's
  // silence, else -1. Unlike the spin-up flag it survives resetRendering, so a
  // loop that wraps where a stop ends opens with a spin-up. It counts only for a
  // block that starts on the very next frame: after a pause in rendering (a
  // stopped transport, unsupported timing) the input was heard in between.
  std::int64_t tapeSilentFrame = -1;
  int tapeTailAge = 0, tapeTailFrames = 1;
  std::optional<LivePlayer::Tail> rushTail; // the pad's Rush: a cut cut off by a restart, fading out
  int rushTailAge = 0;
  // The pad's Rush: a Classic program's cut a switch into Rush cut off, fading out
  // under Rush's track before the effects, so the outgoing effects shape it.
  std::optional<LivePlayer::Tail> rushEntry;
  int rushEntryAge = 0;
  // The pad's Rush: a roll's last cut, running on under the next for 2 ms at each
  // join, from frame rushJoinFrame. rushCut is the roll's last rendered cut.
  std::optional<LivePlayer::Tail> rushJoin;
  // Rush's or Loops' sound at a jump in the host's position, running on for 2 ms
  // under what follows, and under any join that was still fading then.
  std::optional<LivePlayer::Tail> rushJump;
  int rushJumpAge = 0;
  bool joinOverJump = false; // a join began while a jump's run-on was fading, so it fades under it
  int rushJoinAge = 0, rushJoinFrames = 1;
  std::int64_t rushJoinFrame = -1;
  std::size_t rushCut = 0;
  LoopDiagnostics loop; // the pad's Loops: this phrase's loop
  // The pad's Loops: the frames the last quarter-bar points were crossed on, by
  // the tie rule a block activates by, as the Cutter renders, cutting or idle. A
  // capture starts on the frame its pass began on, under any tempo automation.
  struct Crossing {
      std::int64_t quarter = -1; // the bar times four plus the quarter
      std::int64_t frame = -1;
  };
    std::array<Crossing, 8> crossings {};
    std::size_t crossingNext = 0;
    std::int64_t lastCrossing = 0; // the latest quarter noted, as the bar times four plus the quarter
    bool crossingsFresh = true;    // the first frame since a reset: what is behind it wasn't crossed
    std::int64_t holdMostReads = 0;
    // The pad's Loops: the level hold's sum over the snapped loop, a few frames each
    // sample as the track pass records, with the running sum noted every
    // holdCheckpoint frames, so the first repeat sums each level from its last
    // checkpoint, in the same order, at the lengths it plays at.
    struct LoopHold
    {
        double passUnits = 0.0;   // the loop's length in units, from its capture
        double sum = 0.0;         // of the frames summed so far
        std::int64_t next = 0;    // frames summed, from the read frame
        bool started = false;     // the read frame is chosen
        bool done = false;        // the gains are set
    };
    LoopHold hold;
    std::vector<double> holdCheckpoints; // the sum after each holdCheckpoint frames; sized in prepare
    std::int64_t holdReadFrame = -1, holdReads = 0; // the hold's history reads on the frame being rendered
    static constexpr std::int64_t holdCheckpoint = 32;
    static constexpr std::int64_t holdReadsPerFrame = 32;
    std::optional<LivePlayer::Tail> loopRunOn; // the pad's Loops: a replay block's last cut, run on to the next block
    // Classic overlap crossfade (raised cosine over declickFrames) and 1-sample block-end continuation.
    std::optional<LivePlayer::Tail> spliceTail;
    int spliceTailAge = 0, spliceTailFrames = 1;
    bool spliceTailAdditive = false;
    bool switchTailCaptured = false;
    std::optional<LivePlayer::Tail> classicRunOn;
    std::uint64_t classicActivation = 0;
    std::size_t classicCut = 0;
    int classicCutNextAge = 0;
    bool classicLastSounding = false;
    std::optional<std::size_t> fractureCut;
    bool frequencySelected = false;
    double fractureBpm = 0.0;
    std::uint32_t fractureLayouts = 0; // the player's layout the Tape motion last followed
    std::size_t effectsCut = 0; // the cut the effects were last set for
    std::optional<std::size_t> impactCut;
    float crusherGate = 0.0f;
    float combGate = 0.0f;
    float legacyGateStep = 1.0f;
    bool legacyGatesPrimed = false;

    Procedure procedure = Procedure::cutProc11;
    Procedure pendingProcedure = Procedure::cutProc11;
    int unitsPerBar = 8;
    int pendingUnitsPerBar = 8;
    std::uint32_t seed = 1;
    std::uint32_t pendingSeed = 1;
    lc::SliceEnvelope sliceEnvelope{0.0, 0.0, 0.0, lc::SliceCurve::smooth};
    int declickFrames = 0;
    int attackFrames = 0;
    int releaseFrames = 0;

    bool timingSupported = true;
    bool cutting = false;
    bool idle = false, pendingIdle = false, restartPending = false;
    bool phraseCompletionNotified = false;
    bool havePosition = false;
    std::int64_t expectedBar = 0;
    double expectedBeatsIntoBar = 0.0;
    double previousBeatsPerBar = 4.0;

    Timing renderTiming;
    // The host's loop end (exclusive) in this render context, from its bar: loopEndBeats may run past that bar.
    bool loopEndKnown = false;
    std::int64_t loopEndBar = 0;
    double loopEndBeats = 0.0;
    std::int64_t renderBar = 0, renderCursor = 0;
    double renderBeats = 0.0, renderBeatsPerSample = 0.0;
    bool renderContextActive = false;

    std::int64_t phraseBar = 0;
    int phraseBars = 0;
    double blockStart = 0.0;
    double blockEnd = 0.0;
    double phrasePosition = 0.0;
};

static_assert(sizeof(Cutter) <= 256 * 1024,
              "A test holds three Cutters on its stack, and Windows gives a thread 1 MB: put large state on the heap.");

} // namespace livecut::engine
