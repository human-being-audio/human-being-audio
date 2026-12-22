// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ported from Livecut, Copyright 2003-2004 Remy Muller.

#include "engine/Cutter.h"
#include "engine/PerformanceReader.h"

#include <lc/telemetry.h>
#include "engine/RealtimeAssert.h"
#include "engine/PhraseSeed.h"
#include "engine/Accent.h"
#include "engine/Primitives.h"
#include "engine/TransformSpan.h"
#include <bit>
#include <algorithm>

#include <cassert>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace livecut::engine
{

namespace
{
// A host position this many beats away from where the previous buffer ended
// is a jump: a loop, a relocation or a restart.
constexpr double jumpToleranceBeats = 1.0e-3;

// Where a Rush boundary falls exactly half a sample between two frames, rounding in
// the accumulated position, which depends on the host's buffer size, would pick the
// frame. A Rush plan counts a boundary this close as reached, so the earlier frame
// always takes it.
constexpr double rushTieBeats = 1.0e-9;

// A place this close to the host's loop end counts as on it: the host wraps before its frame comes. Ten ties wide, so a
// Rush boundary on the end isn't taken by the tie either, and far within a frame.
constexpr double loopEndToleranceBeats = 1.0e-8;

// How far ahead of its hit a grooved cut opens: past the detector's lateness, and short enough to hear no gap.
constexpr double grooveLeadSeconds = .001;

bool sameMeter(double beatsPerBar, double other) noexcept HBA_NONBLOCKING {
    return std::abs(beatsPerBar - other) <= 1.0e-9;
}
} // namespace

Cutter::Cutter()
    : phraseLog(std::make_unique<lc::PhraseReport>()),
      playedCuts(std::make_unique<std::array<PlayedCut, playedCutCapacity>>()) {}

Cutter::~Cutter() = default;

void Cutter::prepare (double newSampleRate, std::int64_t latencyFrames)
{
    sampleRate = newSampleRate;
    // Retains 24 s of source plus the stream delay and the 20 ms fade / 2 ms
    // interpolation guards, not LivePlayer's default eight 8 s extents (64 s):
    // an 8-bar 4/4 phrase down to 80 BPM, in under 40% of the history memory.
    const auto retained = static_cast<std::size_t>(std::ceil(24.0 * sampleRate)) +
                          static_cast<std::size_t>(latencyFrames) +
                          static_cast<std::size_t>(std::ceil(.020 * sampleRate)) +
                          static_cast<std::size_t>(std::ceil(.002 * sampleRate)) + 2;
    livePlayer.prepare(static_cast<int>(std::ceil(maxBarSeconds * sampleRate)), retained, sampleRate);
    livePlayer.setCrossfadeBoundaries(true);
    bitCrusher.prepare (sampleRate);
    combFilter.prepare (sampleRate);
    fractureReader.prepare (sampleRate);
    printEffects.prepare(sampleRate);
    performanceReader = std::make_unique<PerformanceReader>();
    performanceReader->prepare(sampleRate);
    breakFeel.prepare(sampleRate);
    tapeTailFrames = std::max (1, static_cast<int> (std::lround (.005 * sampleRate)));
    rushJoinFrames = std::max (1, static_cast<int> (std::lround (.002 * sampleRate)));
    legacyGateStep = 1.0f / static_cast<float>(std::max(1, static_cast<int>(std::lround(.002 * sampleRate))));
    crusherGate = 0.0f;
    combGate = 0.0f;
    legacyGatesPrimed = false;
    holdCheckpoints.assign (static_cast<std::size_t> (std::ceil (maxBarSeconds * sampleRate / holdCheckpoint)) + 2, 0.0);
    if (! routeRack.prepare (sampleRate))
        throw std::runtime_error ("Cannot prepare effect rack");
    setSliceEnvelope(sliceEnvelope);
    reset();
}

void Cutter::setProcedure (Procedure newProcedure)
{
    pendingProcedure = newProcedure;
}

void Cutter::setUnitsPerBar (int newUnitsPerBar)
{
    assert (newUnitsPerBar > 0);
    pendingUnitsPerBar = newUnitsPerBar;
}

void Cutter::setIdle (bool newIdle)
{
    pendingIdle = newIdle;
}

void Cutter::restartAtNextUnit()
{
    restartPending = true;
}

void Cutter::setParameters (const CutParameters& newParameters)
{
    params = newParameters;
}

void Cutter::setCrusher (const CrusherParameters& parameters)
{
    crusherParams = parameters;
}

void Cutter::setComb (const CombParameters& parameters)
{
    combParams = parameters;
}

void Cutter::setImpact (const ImpactParameters& parameters)
{
    impactParams = parameters;
}

void Cutter::setFracture (const FractureParameters& parameters)
{
    fractureParams = parameters;
}

void Cutter::setFrequency (const FrequencyParameters& parameters)
{
    frequencyParams = parameters;
}

void Cutter::setResonator (const ResonatorParameters& parameters)
{
    resonatorParams = parameters;
}

void Cutter::setEffectRoute (EffectRoute route)
{
    pendingEffectRoute = route;
    routeRack.requestRoute (route);
}

void Cutter::setSeed (std::uint32_t newSeed)
{
    pendingSeed = newSeed;
    if (!cutting)
        seed = newSeed;
}

void Cutter::setSwing (double percent)
{
    assert (std::isfinite (percent) && percent >= 50.0 && percent <= 75.0);
    pendingSwing = percent;
}
void Cutter::setAccent (float amount)
{
    assert (std::isfinite (amount) && amount >= 0.0f && amount <= 1.0f);
    accent = amount;
}

void Cutter::setTransforms (TransformParameters parameters)
{
    assert (std::isfinite (parameters.thresholdDb) && parameters.thresholdDb >= 3.0 && parameters.thresholdDb <= 24.0);
    assert (std::isfinite (parameters.reverseChance) && parameters.reverseChance >= 0.0 && parameters.reverseChance <= 1.0);
    transformParameters = parameters;
    if (! cutting && (parameters.attackAlign || parameters.reverseChance > 0.0))
        transforms.reason = TransformReason::awaitingCut;
}

void Cutter::setSliceEnvelope(const lc::SliceEnvelope& envelope) noexcept HBA_NONBLOCKING {
    sliceEnvelope = envelope;
    declickFrames = std::max(0, static_cast<int>(std::lround(envelope.declickMs * sampleRate / 1000.0)));
    attackFrames = std::max(0, static_cast<int>(std::lround(envelope.attackMs * sampleRate / 1000.0)));
    releaseFrames = std::max(0, static_cast<int>(std::lround(envelope.releaseMs * sampleRate / 1000.0)));
    livePlayer.setSliceEnvelope(declickFrames, attackFrames, releaseFrames, envelope.curve);
}

void Cutter::setFadeMilliseconds (double milliseconds)
{
    setSliceEnvelope({milliseconds, 0.0, 0.0, lc::SliceCurve::smooth});
}

void Cutter::reset() noexcept HBA_NONBLOCKING {
    resetRendering();
    rushJoin.reset();
    rushJump.reset();
    tapeSilentFrame = -1;
    livePlayer.resetSource();
    breakFeel.reset();
    transforms = {};
}

void Cutter::resetRendering() noexcept HBA_NONBLOCKING {
    // A jump in the host's position (a seek, a loop's wrap) lets the roll's sound
    // run on under what follows, as at its own joins. It counts only if rendering
    // carries on from the next frame. A join still fading keeps fading over it, so
    // the two crossfades nest: what was heard fades to what follows.
    // A Loops track is the input itself, which whatever follows plays too.
    if (const auto sound = activePlan.loops && ! loopsReplay (activePlan) ? std::nullopt : rushSound (renderCursor))
    {
        rushJump = sound;
        rushJumpAge = 0;
        joinOverJump = false;
        rushJoinFrame = renderCursor;
    }
    cutting = false;
    restartPending = false;
    phraseCompletionNotified = false;
    havePosition = false;
    emittedBar = false;
    queueHead = queued = 0;
    hasActivePlan = false;
    processingError = Error::none;
    cursor = {};
    livePlayer.resetRendering();
    fractureReader.reset();
    printEffects.reset();
    if (performanceReader)
        performanceReader->reset();
    routeRack.reset();
    crusherGate = 0.0f;
    combGate = 0.0f;
    legacyGatesPrimed = false;
    bitCrusher.clear();
    combFilter.clear();
    fractureCut.reset();
    frequencySelected = false;
    fractureBpm = 0;
    planner.resetRendering();
    tapeTail.reset();
    tapeRunOn.reset();
    rushTail.reset();
    rushEntry.reset();
    loop = {};
    hold = {};
    loopRunOn.reset();
    spliceTail.reset();
    classicRunOn.reset();
    classicLastSounding = false;
    classicCut = 0;
    classicCutNextAge = 0;
    classicActivation = 0;
    switchTailCaptured = false;
    crossings = {};
    crossingsFresh = true;
    impactCut.reset();
    renderContextActive = false;
}

// What Rush or Loops plays from `frame` on, as a tail: the cut it was playing, run
// on past its end if it has just ended, or the input once a track block has run
// out. A Loops replay block that has run out plays its last cut on.
std::optional<LivePlayer::Tail> Cutter::rushSound(std::int64_t frame) const noexcept HBA_NONBLOCKING {
    if (! hasActivePlan || ! seamless (activePlan))
        return std::nullopt;
    const auto& activeCuts = livePlayer.cuts();
    const auto index = livePlayer.currentCut();
    if (loopsReplay(activePlan) && !activeCuts.empty()) {
        if (index >= activeCuts.size())
            return loopRunOn ? loopRunOn : livePlayer.tail(activeCuts.size() - 1, activeCuts.back().size);
        if (rushCut < activeCuts.size() && index != rushCut)
            return livePlayer.tail(rushCut, activeCuts[rushCut].size);
        return livePlayer.tail();
    }
    if (activePlan.rush && activeCuts.size() >= 2 && rushCut < activeCuts.size() && index != rushCut)
        return livePlayer.tail(rushCut, activeCuts[rushCut].size);
    if (index < activeCuts.size())
        return livePlayer.tail();
    LivePlayer::Tail input;
    input.source = livePlayer.sourceAtFrame (frame);
    return input;
}

// The pad's Loops, as its block activates. A track block reads from the frame it
// starts on, and the first one in a phrase captures the pass it starts in, from
// that pass's first frame, if it is in this epoch. A replay reads the phrase's loop
// from 2 ms before its start, at each level's gain.
void Cutter::startLoopsBlock(const Timing& timing) noexcept HBA_NONBLOCKING {
    const auto frame = planningSource.firstFrame;
    const auto bounds = sourceContext != nullptr ? sourceContext->sourceBoundsAt (frame) : std::nullopt;
    const auto first = std::max (bounds ? bounds->first : std::int64_t { 0 }, livePlayer.retainedSource().firstFrame);
    const auto replay = activePlan.count > 0 && activePlan.cuts[0].loopLevel > 0;
    if (! replay)
    {
        activePlan.source = planningSource;
        if (loop.captureFrame < 0 && activePlan.loopIntoPass >= 0.0)
        {
            // The frame the pass began on, as the Cutter crossed it: the quarter-bar
            // point at its start, reached by the test its block would activate by.
            const auto unitsPerBarHere = static_cast<double> (activePlan.unitsPerBar);
            const auto passStart = activePlan.start - activePlan.loopIntoPass;
            const auto passBars = std::floor ((passStart + 1.0e-9) / unitsPerBarHere);
            const auto quarter = (activePlan.phraseBar + static_cast<std::int64_t> (passBars)) * 4
                               + std::llround ((passStart - passBars * unitsPerBarHere) * 4.0 / unitsPerBarHere);
            std::int64_t capture = -1;
            for (const auto& crossing : crossings)
                if (crossing.quarter == quarter)
                    capture = crossing.frame;
            if (capture >= first)
            {
                loop.captureFrame = std::min (capture, frame);
                hold.passUnits = activePlan.loopPass;
                loopSourceUnits = passStart;
            }
            // A phrase begun mid-pass captures only if the pass's start was heard.
            if (activePlan.reportPhrase == phraseIdentity && activePlan.start == phraseStartUnits &&
                activePlan.loopIntoPass > 0.0)
                carry.loopHeard = loop.captureFrame >= 0;
        }
        return;
    }
    LC_ASSERT(loop.captureFrame >= 0);
    if (! hold.done)
    {
        // Finish the level hold at the lengths the repeats play at, this block's
        // tempo, up to this frame: each from its last checkpoint, in the same order.
        if (! hold.started)
            snapLoop (timing, frame);
        sumLoopHold (frame, std::numeric_limits<std::int64_t>::max());
        const auto& cut = activePlan.cuts[0];
        const auto loopFrames = cut.units * std::exp2 (cut.loopLevel - 1) * samplesPerUnit (timing);
        std::array<std::int64_t, 4> lengths {};
        for (std::size_t level = 0; level < lengths.size(); ++level)
            lengths[level] = std::max<std::int64_t> (1, std::lround (loopFrames / std::exp2 (static_cast<double> (level))));
        const auto recorded = std::min(lengths[0], std::min(frame + 1 - loop.readFrame, hold.next));
        const auto whole = loopHoldSumTo (recorded, frame) / static_cast<double> (std::max<std::int64_t> (recorded, 1));
        for (std::size_t level = 1; level < lengths.size(); ++level)
        {
            const auto part = lengths[level] <= recorded ? loopHoldSumTo (lengths[level], frame) / static_cast<double> (lengths[level]) : 0.0;
            loop.gains[level] = part > whole && part > 0.0 ? static_cast<float> (std::sqrt (whole / part)) : 1.0f;
            // The loop holds at least its first part's energy, so no gain falls under 2^(-level/2).
            LC_ASSERT(loop.gains[level] >= std::exp2(-.5 * static_cast<double>(level)) - 1.0e-3);
        }
        hold.done = true;
    }
    activePlan.source = livePlayer.sourceAtFrame (loop.readFrame);
    // Room for a snap and a join's run-on past the end of the longest loop.
    activePlan.source.frameCount += static_cast<std::int64_t> (std::ceil (.025 * sampleRate));
    for (std::size_t i = 0; i < activePlan.count; ++i)
        activePlan.cuts[i].amp *= loop.gains[static_cast<std::size_t> (activePlan.cuts[i].loopLevel - 1)];
}

// The pad's Loops: choose the phrase's read frame. Snap to the nearest hit within
// 20 ms, or a quarter of the loop, of the capture's first frame; every frame of
// that window has been analysed by now. Then 2 ms of preroll before it.
void Cutter::snapLoop(const Timing& timing, std::int64_t frame) noexcept HBA_NONBLOCKING {
    const auto bounds = sourceContext != nullptr ? sourceContext->sourceBoundsAt (frame) : std::nullopt;
    const auto first = std::max (bounds ? bounds->first : std::int64_t { 0 }, livePlayer.retainedSource().firstFrame);
    const auto loopFrames = hold.passUnits * samplesPerUnit (timing);
    const auto preroll = static_cast<std::int64_t> (std::ceil (.002 * sampleRate));
    auto start = loop.captureFrame;
    if (onsetDetector != nullptr && bounds)
    {
        const auto radius = std::min (static_cast<std::int64_t> (std::ceil (.020 * sampleRate)),
                                      static_cast<std::int64_t> (loopFrames / 4.0));
        const OnsetDetector::SourceBounds epoch { bounds->epoch, bounds->first, bounds->end ? *bounds->end : onsetDetector->nextFrame() };
        if (const auto hit = onsetDetector->nearest (epoch, start, std::max (bounds->first, start - radius), start + radius + 1, 3.0))
        {
            start = hit->frame;
            loop.snapped = true;
        }
    }
    loop.readFrame = std::max (first, start - preroll);
    hold.next = 0;
    hold.sum = 0.0;
    holdCheckpoints[0] = 0.0;
    hold.started = true;
}

// The pad's Loops: the level hold's running sum of the loop's energy, from its read
// frame, at most `most` frames of history, never past the frame being rendered or
// the loop's end. It notes the sum at each level's length on the way.
void Cutter::sumLoopHold(std::int64_t frame, std::int64_t most) noexcept HBA_NONBLOCKING {
    const auto capacity = static_cast<std::int64_t> (holdCheckpoints.size() - 1) * holdCheckpoint;
    const auto end = std::min (frame + 1 - loop.readFrame, capacity);
    std::int64_t reads = 0;
    for (; hold.next < end && reads < most; ++reads)
    {
        if (const auto raw = livePlayer.rawFrame (loop.readFrame + hold.next))
            hold.sum += static_cast<double> (raw->left) * raw->left + static_cast<double> (raw->right) * raw->right;
        if (++hold.next % holdCheckpoint == 0)
            holdCheckpoints[static_cast<std::size_t> (hold.next / holdCheckpoint)] = hold.sum;
    }
    if (holdReadFrame != frame)
    {
        holdReadFrame = frame;
        holdReads = 0;
    }
    holdReads += reads;
    holdMostReads = std::max (holdMostReads, holdReads);
}

// The pad's Loops: the hold's sum over the loop's first `length` frames, from the
// checkpoint at or before it, adding the rest in the same order as the running sum.
double Cutter::loopHoldSumTo(std::int64_t length, std::int64_t frame) noexcept HBA_NONBLOCKING {
    const auto checkpoint = length / holdCheckpoint;
    auto sum = holdCheckpoints[static_cast<std::size_t> (checkpoint)];
    std::int64_t reads = 0;
    for (auto i = checkpoint * holdCheckpoint; i < length; ++i, ++reads)
        if (const auto raw = livePlayer.rawFrame (loop.readFrame + i))
            sum += static_cast<double> (raw->left) * raw->left + static_cast<double> (raw->right) * raw->right;
    if (holdReadFrame != frame)
    {
        holdReadFrame = frame;
        holdReads = 0;
    }
    holdReads += reads;
    holdMostReads = std::max (holdMostReads, holdReads);
    return sum;
}

void Cutter::captureOutgoingTail(std::int64_t frame, int minCrossfadeFrames) noexcept HBA_NONBLOCKING {
    if (!hasActivePlan)
        return;
    if (activePlan.fracture.procedure == FractureProcedure::tapeCut) {
        tapeTail = tapeRunOn ? tapeRunOn : fractureReader.tail();
        tapeTailAge = 0;
        if (tapeTail)
            return;
    }
    if (seamless(activePlan)) {
        rushTail = rushSound(frame);
        rushTailAge = 0;
        return;
    }
    const int crossFrames = std::max(declickFrames, minCrossfadeFrames);
    if (crossFrames <= 0)
        return;
    std::optional<LivePlayer::Tail> outTail;
    if (activePlan.fracture.procedure == FractureProcedure::classic) {
        if (classicRunOn)
            outTail = classicRunOn;
        else if (classicLastSounding && classicActivation == activations && classicCut < livePlayer.cuts().size())
            outTail = livePlayer.tail(classicCut, classicCutNextAge);
    }
    if (outTail) {
        spliceTail = outTail;
        spliceTailAge = 0;
        spliceTailFrames = crossFrames;
        spliceTailAdditive = (attackFrames > 0);
    } else if (attackFrames == 0 &&
               (activePlan.fracture.procedure != FractureProcedure::classic || !classicLastSounding)) {
        LivePlayer::Tail silence;
        silence.source = livePlayer.sourceAtFrame(frame);
        silence.ll = silence.lr = silence.rl = silence.rr = 0.0f;
        spliceTail = silence;
        spliceTailAge = 0;
        spliceTailFrames = crossFrames;
        spliceTailAdditive = false;
    }
}

void Cutter::mixSpliceTail(float& left, float& right) noexcept HBA_NONBLOCKING {
    if (!spliceTail)
        return;
    float tailLeft = 0.0f, tailRight = 0.0f;
    if (spliceTail->next(livePlayer, tailLeft, tailRight)) {
        const float u = std::min(1.0f, static_cast<float>(spliceTailAge + 1) /
                                           static_cast<float>(std::max(1, spliceTailFrames) + 1));
        const float w = 0.5f + 0.5f * std::cos(std::numbers::pi_v<float> * u);
        if (spliceTailAdditive) {
            left += w * tailLeft;
            right += w * tailRight;
        } else {
            left = w * tailLeft + (1.0f - w) * left;
            right = w * tailRight + (1.0f - w) * right;
        }
    }
    if (++spliceTailAge >= spliceTailFrames)
        spliceTail.reset();
}

void Cutter::mixTail(std::optional<LivePlayer::Tail>& tail, int& age, int frames, float& left,
                     float& right) noexcept HBA_NONBLOCKING {
    if (! tail)
        return;
    // A linear crossfade that starts wholly on the tail, which continues the sample before.
    float tailLeft = 0.0f, tailRight = 0.0f;
    if (tail->next (livePlayer, tailLeft, tailRight))
    {
        const auto weight = static_cast<float> (frames - age) / static_cast<float> (frames);
        left = weight * tailLeft + (1.0f - weight) * left;
        right = weight * tailRight + (1.0f - weight) * right;
    }
    if (++age >= frames)
        tail.reset();
}

void Cutter::drop(int sampleOffset, Observer* observer) noexcept HBA_NONBLOCKING {
    cutting = false;
    queueHead = queued = 0;
    hasActivePlan = false;
    performanceReader->reset();
    printEffects.reset();
    planner.forgetSpinUp(); // what follows a drop starts on the track
    tapeRunOn.reset();
    cursor = {};
    livePlayer.resetRendering();
    if (processingError == Error::planOverflow || processingError == Error::sourceUnavailable)
        processingError = Error::none;
    if (observer != nullptr)
        observer->discontinuity (sampleOffset);
}

void Cutter::process(float* left, float* right, int numSamples, const Timing& timing, const Position& position,
                     Observer* observer, std::optional<double> beatsToLoopEnd) noexcept HBA_NONBLOCKING {
    const auto first = nextInputFrame();
    beginRenderContext(timing, position, first, 0, observer, beatsToLoopEnd);
    for (int i = 0; i < numSamples; ++i)
    {
        ingestInputFrame (first + i, { left[i], right[i] });
        renderOne (first + i, left[i], right[i], i, observer);
    }
    endRenderContext (numSamples, observer);
}

bool Cutter::ingestInputFrame(std::int64_t frame, StereoFrame raw) noexcept HBA_NONBLOCKING {
    if (frame != nextInputFrame() || ! livePlayer.ingestFrame (raw.left, raw.right))
    {
        processingError = Error::renderDiscontinuity;
        return false;
    }
    return true;
}

void Cutter::beginRenderContext(const Timing& timing, const Position& position, std::int64_t firstFrame,
                                int sampleOffset, Observer* observer,
                                std::optional<double> beatsToLoopEnd) noexcept HBA_NONBLOCKING {
    loopEndKnown = false;
    if (renderContextActive || firstFrame < 0 || firstFrame > nextInputFrame())
    {
        processingError = Error::renderDiscontinuity;
        return;
    }
    timingSupported = timing.bpm > 0.0
                   && timing.beatsPerBar > 0.0
                   && timing.beatsPerBar * 60.0 / timing.bpm <= maxBarSeconds;

    if (! timingSupported)
    {
        resetRendering();
        if (observer != nullptr)
            observer->discontinuity (sampleOffset);
        renderContextActive = true;
        renderCursor = firstFrame;
        return; // the input passes through untouched
    }

    // Count a position outside its bar (a host's stale bar start, or a count-in
    // before bar 0) into the bar it actually falls in.
    const auto barsOver = std::floor (position.beatsIntoBar / timing.beatsPerBar);
    auto bar = position.bar + static_cast<std::int64_t> (barsOver);
    auto beats = position.beatsIntoBar - barsOver * timing.beatsPerBar;

    // The host's loop end, counted from this bar.
    if (beatsToLoopEnd && std::isfinite(*beatsToLoopEnd) && *beatsToLoopEnd > 0.0) {
        loopEndKnown = true;
        loopEndBar = bar;
        loopEndBeats = beats + *beatsToLoopEnd;
    }

    const auto meterChanged = havePosition && !sameMeter(previousBeatsPerBar, timing.beatsPerBar);
    if (havePosition)
    {
        const auto drift = static_cast<double> (bar - expectedBar) * timing.beatsPerBar + (beats - expectedBeatsIntoBar);

        if (std::abs (drift) > jumpToleranceBeats)
            resetRendering();
    }

    // A queued onset off the straight grid belongs to its original meter, including when the
    // new bar has no complete eighth pair. A meter change with a straight grid
    // on both sides needs no reset.
    if (meterChanged) {
        const auto warped = grid.warps(previousBeatsPerBar);
        breakFeel.forget();
        if (cutting)
            layGrid(bar, beats, timing);
        if (warped || grid.warps(timing.beatsPerBar))
            resetRendering();
    }

    if (observer != nullptr && (! havePosition || meterChanged))
        observer->discontinuity (sampleOffset);
    previousBeatsPerBar = timing.beatsPerBar;
    blockOutlivedMeter = blockOutlivedMeter || meterChanged;

    if (cutting && !grid.warps(timing.beatsPerBar))
        retimeBlock(bar, beats, timing);

    performanceFrames = 0;
    renderTiming = timing;
    renderBar = bar;
    renderBeats = beats;
    renderBeatsPerSample = timing.bpm / 60.0 / sampleRate;
    renderCursor = firstFrame;
    renderContextActive = true;
}

Position Cutter::renderPosition() const noexcept HBA_NONBLOCKING {
    if (renderBeats >= renderTiming.beatsPerBar - 0.5 * renderBeatsPerSample)
        return { renderBar + 1, renderBeats - renderTiming.beatsPerBar };
    return { renderBar, renderBeats };
}

void Cutter::renderOne(std::int64_t frame, float& left, float& right, int sampleOffset,
                       Observer* observer) noexcept HBA_NONBLOCKING {
    cursor = {};
    if (! renderContextActive || frame != renderCursor || frame >= nextInputFrame())
    {
        processingError = Error::renderDiscontinuity;
        left = right = 0.0f;
        return;
    }
    ++renderCursor;
    if (! timingSupported)
    {
        if (observer != nullptr)
            observer->processOutput (sampleOffset, left, right, left, right);
        return;
    }
    const auto& timing = renderTiming;
    auto& bar = renderBar;
    auto& beats = renderBeats;
    const auto beatsPerSample = renderBeatsPerSample;
    // What this frame reaches: a place within half a sample of it, short of the host's loop end. The end is exclusive
    // (the host wraps before its place comes), so nothing placed on it starts in this pass: no bar line, phrase, block
    // or cut (holdCutStart), even where the end lies in this frame's later half.
    // A host that plays past the end without wrapping is followed as if it weren't looping.
    const auto toLoopEnd = beatsToLoopEnd(bar, beats);
    const auto beforeLoopEnd = toLoopEnd > 0.0 && std::isfinite(toLoopEnd);
    const auto halfSampleBeats =
        beforeLoopEnd ? std::min(0.5 * beatsPerSample, toLoopEnd - loopEndToleranceBeats) : 0.5 * beatsPerSample;
    const auto dryLeft = left;
    const auto dryRight = right;
    planningSource = livePlayer.sourceAtFrame (frame);
    livePlayer.renderingFrame(frame);

    const auto tie = cutting && hasActivePlan && seamless (activePlan) ? rushTieBeats : 0.0;

    trackQuarters (frame, bar, beats, halfSampleBeats, beatsPerSample, timing.beatsPerBar);

    // A sample within half a sample of the bar line starts the next bar.
    if (beats >= timing.beatsPerBar - halfSampleBeats - tie)
    {
        beats -= timing.beatsPerBar;
        ++bar;
    }

    if (idle != pendingIdle)
    {
        idle = pendingIdle;
        if (idle && cutting)
            drop (sampleOffset, observer);
        // The pad has faded out by now, so forgetting the rack's tails is
        // inaudible, and the next engage starts clean rather than stale.
        if (idle)
        {
            routeRack.reset();
            impactCut.reset();
        }
    }

    if (restartPending)
    {
        if (! cutting)
            restartPending = false;
        else
        {
            // Check the current grid before applying a pending subdivision.
            const auto unitsIntoBar = beats * unitsPerBar / timing.beatsPerBar;
            const auto halfSample = halfSampleBeats * unitsPerBar / timing.beatsPerBar;
            if (std::ceil (unitsIntoBar - halfSample) < unitsIntoBar + halfSample)
            {
                restartPending = false;
                // A Tape motion cut off here plays on, fading out under what follows.
                if (hasActivePlan && activePlan.fracture.procedure == FractureProcedure::tapeCut)
                {
                    tapeTail = tapeRunOn ? tapeRunOn : fractureReader.tail();
                    tapeTailAge = 0;
                }
                // So does Rush's sound: a roll's repeat fades out rather than splicing.
                // A Loops track into a new Loops phrase, whose first block is a track too,
                // is the input into the input: nothing to fade.
                const auto trackIntoTrack = hasActivePlan && activePlan.loops && ! loopsReplay (activePlan)
                                         && pendingProcedure == Procedure::loops && fractureParams.procedure == FractureProcedure::classic;
                if (hasActivePlan && seamless (activePlan) && ! trackIntoTrack)
                {
                    rushTail = rushSound (frame);
                    rushTailAge = 0;
                }
                // A switch into Rush lets a Classic program's cut fade out the same
                // way under Rush's track, but before the effects, so a filter the
                // outgoing program held as it fades shapes it too. Silence fades
                // in from silence.
                else if (! trackIntoTrack && hasActivePlan && (pendingProcedure == Procedure::rush || pendingProcedure == Procedure::loops) && fractureParams.procedure == FractureProcedure::classic
                         && activePlan.fracture.procedure == FractureProcedure::classic)
                {
                    // On a cut boundary, the cut that was playing, run on past its end.
                    const auto& playing = livePlayer.cuts();
                    const auto index = livePlayer.currentCut();
                    rushEntry = index > 0 && (index >= playing.size() || livePlayer.currentCutAge() == 0)
                                 ? livePlayer.tail (index - 1, playing[index - 1].size)
                                 : livePlayer.tail();
                    if (! rushEntry)
                    {
                        // A readable source, at zero gain: the fade starts from silence.
                        LivePlayer::Tail silence;
                        silence.source = livePlayer.sourceAtFrame (frame);
                        silence.ll = silence.lr = silence.rl = silence.rr = 0.0f;
                        rushEntry = silence;
                    }
                    rushEntryAge = 0;
                }
                drop (sampleOffset, observer);
            }
        }
    }

    // While nothing is being cut, structural changes take effect at once,
    // so the start position below is counted in the new subdivision.
    if (! cutting)
        applyStructuralChanges();

    const auto unitsPerBeat = unitsPerBar / timing.beatsPerBar;
    const auto unitsIntoBar = beats * unitsPerBeat;
    const auto halfSample = halfSampleBeats * unitsPerBeat;
    const auto tieUnits = tie * unitsPerBeat;

    breakFeel.process({dryLeft, dryRight}, frame, beats, FeelGrid::stepsIn(timing.beatsPerBar));

    const auto newBar = unitsIntoBar < halfSample && (! emittedBar || lastEmittedBar != bar);
    const auto phraseEnding = cutting && (static_cast<double> (bar - phraseBar) * unitsPerBar + unitsIntoBar >= phraseBars * unitsPerBar - halfSample - tieUnits);
    if (phraseEnding && ! phraseCompletionNotified)
    {
        if (observer != nullptr)
            observer->phraseCompleted (sampleOffset);
        phraseCompletionNotified = true;
    }
    if (newBar)
    {
        emittedBar = true;
        lastEmittedBar = bar;
        routeRack.requestRoute (pendingEffectRoute);
        routeRack.barStarted();
        if (cutting)
            layGrid(bar, beats, timing);
        if (observer != nullptr)
            observer->barStarted (sampleOffset, bar);
    }

    if (! cutting)
    {
        // Phrases may begin on any unit boundary, counted from the start of the bar.
        const auto boundary = std::ceil (unitsIntoBar - halfSample);

        if (! idle && boundary < unitsIntoBar + halfSample)
        {
            startPhrase (bar, static_cast<int> (boundary), timing);
            if (observer != nullptr)
                observer->phraseStarted (sampleOffset, boundary == 0.0);
        }
    }
    else
    {
        const auto barsIntoPhrase = static_cast<int> (bar - phraseBar);
        const auto unitsIntoPhrase = barsIntoPhrase * unitsPerBar + unitsIntoBar;
        // Swing waits for the next phrase; Grid changes land on the next bar line; Mode and Seed changes switch
        // cleanly on the next beat that falls on the grid.
        const auto gridChange = pendingUnitsPerBar != unitsPerBar;
        const auto ideaChange = pendingProcedure != procedure || fractureParams.procedure != fractureProcedure ||
                                (!performing && pendingSeed != seed) || performing != performanceParams.enabled;
        const auto beatBoundary = std::ceil(beats - halfSampleBeats);
        const auto onBeat = beatBoundary < beats + halfSampleBeats;
        const auto beatUnitsExact = beatBoundary * unitsPerBar / timing.beatsPerBar;
        const auto beatUnitInt = std::llround(beatUnitsExact);
        // A block is planned as the input reaches its place, which Groove can put before or after the grid's.
        const auto blockDue = [&]() noexcept HBA_NONBLOCKING {
            if (!grid.bent())
                return unitsIntoPhrase >= blockEnd - halfSample - tieUnits;
            const auto bars = std::floor(blockEnd / unitsPerBar);
            const auto place = grid.readAt((blockEnd - bars * unitsPerBar) / unitsPerBeat);
            return barsIntoPhrase * timing.beatsPerBar + beats >=
                   bars * timing.beatsPerBar + place - halfSampleBeats - tie;
        };
        const auto onBeatUnit = onBeat && std::abs(beatUnitsExact - static_cast<double>(beatUnitInt)) < 1.0e-6;

        if (unitsIntoPhrase >= phraseBars * unitsPerBar - halfSample - tieUnits)
        {
            if (observer != nullptr && ! phraseCompletionNotified)
                observer->phraseCompleted (sampleOffset);
            startPhrase(bar, 0, timing, true);
            if (observer != nullptr)
                observer->phraseStarted (sampleOffset, true);
        } else if (ideaChange && onBeatUnit) {
            captureOutgoingTail(frame, rushJoinFrames);
            switchTailCaptured = true;
            queueHead = queued = 0;
            const bool onBarLine = beatUnitInt == 0;
            startPhrase(bar, static_cast<int>(beatUnitInt), timing, onBarLine);
            if (observer != nullptr)
                observer->phraseStarted(sampleOffset, onBarLine);
        } else if (gridChange && unitsIntoBar < halfSample) {
            applyStructuralChanges(true);
            layGrid(bar, beats, timing);
            blockEnd = barsIntoPhrase * unitsPerBar;
            planBlock (timing);
        } else if (blockDue()) {
            planBlock (timing);
        }
    }

    // The pad's Loops: once the window round the capture is analysed, snap, then sum
    // the level hold a few frames a sample, so the first repeat has little left to do.
    if (cutting && loop.captureFrame >= 0 && ! hold.done && hasActivePlan && activePlan.loops)
    {
        if (! hold.started)
        {
            const auto loopFrames = hold.passUnits * samplesPerUnit (timing);
            const auto radius = std::min (static_cast<std::int64_t> (std::ceil (.020 * sampleRate)), static_cast<std::int64_t> (loopFrames / 4.0));
            const auto window = onsetDetector != nullptr ? static_cast<std::int64_t> (onsetDetector->windowFrames()) : 0;
            if (frame >= loop.captureFrame + radius + window + 1)
                snapLoop (timing, frame);
        }
        if (hold.started)
            sumLoopHold (frame, holdReadsPerFrame);
    }
    activatePlans (bar, beats, halfSampleBeats, timing);
    if (cutting && hasActivePlan && processingError == Error::none)
    {
        if (grid.warps(timing.beatsPerBar))
            renderSwung(left, right, bar, beats, beatsPerSample, halfSampleBeats, timing, frame + 1);
        else
        {
            if (beforeLoopEnd) {
                // The loop's end, in units into the block. A Tape or Grain cut's reader was prepared for its own
                // frames only, so the cut before a held one falls silent rather than reading on.
                const auto bars = static_cast<double>(loopEndBar - activePlan.phraseBar);
                const auto beatsIn = loopEndBeats - loopEndToleranceBeats;
                livePlayer.holdCutStart((bars + beatsIn / timing.beatsPerBar) * activePlan.unitsPerBar -
                                            activePlan.start,
                                        activePlan.fracture.procedure == FractureProcedure::classic);
            }
            renderSource (frame,left,right,true);
        }
        if (livePlayer.hasSourceError())
        {
            processingError = Error::sourceUnavailable;
            transforms.reason = TransformReason::sourceLost;
        }

        if (activePlan.planned.performanceBeat >= 0) {
            left = dryLeft;
            right = dryRight;
            renderPerformance(left, right, bar, beats);
        }

        mixTail (rushEntry, rushEntryAge, tapeTailFrames, left, right);
        mixSpliceTail(left, right);

        if (observer)
            observer->beforeEffects(left, right);
        // 2 ms smooth bypass gate ramps + idle early-out on BitCrusher & Comb:
        // prime on first cut after reset, then ramp smoothly on any live toggle.
        if (!legacyGatesPrimed) {
            crusherGate = crusherParams.enabled ? 1.0f : 0.0f;
            combGate = combParams.enabled ? 1.0f : 0.0f;
            legacyGatesPrimed = true;
        }
        const float prevCrusherGate = crusherGate;
        crusherGate = crusherParams.enabled ? std::min(1.0f, crusherGate + legacyGateStep)
                                            : std::max(0.0f, crusherGate - legacyGateStep);
        if (crusherGate > 0.0f) {
            auto crushedLeft = left;
            auto crushedRight = right;
            bitCrusher.process(crushedLeft, crushedRight);
            left += crusherGate * (crushedLeft - left);
            right += crusherGate * (crushedRight - right);
        } else if (prevCrusherGate > 0.0f) {
            bitCrusher.clear();
        }

        const float prevCombGate = combGate;
        combGate =
            combParams.enabled ? std::min(1.0f, combGate + legacyGateStep) : std::max(0.0f, combGate - legacyGateStep);
        if (combGate > 0.0f) {
            auto combedLeft = left;
            auto combedRight = right;
            combFilter.process(combedLeft, combedRight);
            left += combGate * (combedLeft - left);
            right += combGate * (combedRight - right);
        } else if (prevCombGate > 0.0f) {
            combFilter.clear();
        }

        routeRack.process (left, right);

        if (livePlayer.currentCut() != effectsCut)
            startEffectsCut();
    }

    const auto silent = cutting && hasActivePlan && processingError == Error::none
                     && activePlan.fracture.procedure == FractureProcedure::tapeCut
                     && activePlan.fracture.tape.layout == FractureParameters::Tape::Layout::stops
                     && fractureReader.diagnostics().tapeSpeed <= 0.0;
    tapeSilentFrame = silent ? frame : -1;

    if (tapeTail)
    {
        // A linear crossfade over 5 ms, starting wholly on the tail, which
        // continues the sample before the restart.
        float tailLeft = 0.0f, tailRight = 0.0f;
        if (tapeTail->next (livePlayer, tailLeft, tailRight))
        {
            const auto weight = static_cast<float> (tapeTailFrames - tapeTailAge) / static_cast<float> (tapeTailFrames);
            left = weight * tailLeft + (1.0f - weight) * left;
            right = weight * tailRight + (1.0f - weight) * right;
        }
        if (++tapeTailAge >= tapeTailFrames)
            tapeTail.reset();
    }

    // The same crossfade as Tape's, from Rush's sound before the restart.
    mixTail (rushTail, rushTailAge, tapeTailFrames, left, right);

    // A roll's join: its last cut runs on under what follows for 2 ms.
    if (frame != rushJoinFrame)
    {
        rushJoin.reset(); // rendering paused since they began
        rushJump.reset();
    }
    // The later of a jump's run-on and a join fades under the earlier, so each
    // starts from exactly what was heard.
    if (joinOverJump)
    {
        mixTail (rushJoin, rushJoinAge, rushJoinFrames, left, right);
        mixTail (rushJump, rushJumpAge, rushJoinFrames, left, right);
    }
    else
    {
        mixTail (rushJump, rushJumpAge, rushJoinFrames, left, right);
        mixTail (rushJoin, rushJoinAge, rushJoinFrames, left, right);
    }
    rushJoinFrame = frame + 1;

    if (cutting && hasActivePlan && processingError == Error::none &&
        !printEffects.process(left, right, activePlan.fracture, activePlan.impactSeed, bar, beats, beatsPerSample,
                              timing.beatsPerBar))
        processingError = Error::sourceUnavailable;
    if (processingError != Error::none) {
        left = right = 0.0f;
        cursor = {};
    }
    if (observer != nullptr)
        observer->processOutput (sampleOffset, dryLeft, dryRight, left, right);

    beats += beatsPerSample;
}

void Cutter::endRenderContext(int sampleOffset, Observer* observer) noexcept HBA_NONBLOCKING {
    if (! renderContextActive)
        return;
    renderContextActive = false;
    if (! timingSupported)
        return;
    const auto& timing = renderTiming;
    auto& bar = renderBar;
    auto& beats = renderBeats;
    const auto halfSampleBeats = 0.5 * renderBeatsPerSample;

    if (beats >= timing.beatsPerBar - halfSampleBeats)
    {
        beats -= timing.beatsPerBar;
        ++bar;
    }

    havePosition = true;
    expectedBar = bar;
    expectedBeatsIntoBar = beats;

    if (cutting)
    {
        phrasePosition =
            static_cast<double>((bar - phraseBar) * unitsPerBar) + beats * unitsPerBar / timing.beatsPerBar;
        logicalPhrasePosition = static_cast<double>((bar - phraseBar) * unitsPerBar) +
                                grid.placeAt(beats, bar) * unitsPerBar / timing.beatsPerBar;
        if (! phraseCompletionNotified && phrasePosition >= phraseBars * unitsPerBar - halfSampleBeats * unitsPerBar / timing.beatsPerBar)
        {
            if (observer != nullptr)
                observer->phraseCompleted (sampleOffset);
            phraseCompletionNotified = true;
        }
    }
}

double Cutter::beatsToLoopEnd(std::int64_t bar, double beats) const noexcept HBA_NONBLOCKING {
    if (!loopEndKnown)
        return std::numeric_limits<double>::infinity();
    return static_cast<double>(loopEndBar - bar) * renderTiming.beatsPerBar + loopEndBeats - beats;
}

double Cutter::samplesPerUnit(const Timing& timing) const noexcept HBA_NONBLOCKING {
    return sampleRate * 60.0 / timing.bpm * timing.beatsPerBar / unitsPerBar;
}

// Rush's tie rule, the one test every Rush and Loops boundary is reached by: on the
// frame at `beats`, a boundary at `boundary` beats into the bar is reached once it
// lies no more than half a sample after the frame, or with `tie` 10^-9 beats more,
// so the earlier of two frames takes a boundary exactly half a sample between them.
// Other blocks activate by the same test without the tie.
bool Cutter::reached(double boundary, double beats, double halfSample, bool tie) noexcept HBA_NONBLOCKING {
    return ! (boundary > beats + halfSample + (tie ? rushTieBeats : 0.0));
}

// The pad's Loops: note the frame each quarter-bar point is crossed on, by the test
// a block on it would activate by, before this frame's bar line wraps the position.
// The next bar's line counts as its fourth quarter, so an idle Cutter, whose wrap
// doesn't take a tie, notes it on the same frame a Rush or Loops bar line would start.
void Cutter::trackQuarters(std::int64_t frame, std::int64_t bar, double beats, double halfSample, double beatsPerSample,
                           double beatsPerBar) noexcept HBA_NONBLOCKING {
    const auto boundary = [&] (int q)
    {
        // As planBlock places a block on it: its units into the bar, in beats.
        const auto place = static_cast<double>(q) * unitsPerBar / 4.0 * beatsPerBar / unitsPerBar;
        return grid.bent() ? grid.readAt(place) : place;
    };
    if (crossingsFresh)
    {
        // What was reached before this frame wasn't crossed in this epoch.
        lastCrossing = bar * 4 - 1;
        for (int q = 0; q <= 4; ++q)
            if (reached (boundary (q), beats - beatsPerSample, halfSample, true))
                lastCrossing = bar * 4 + q;
        crossingsFresh = false;
    }
    for (int q = 0; q <= 4; ++q)
    {
        const auto quarter = bar * 4 + q;
        if (quarter <= lastCrossing || ! reached (boundary (q), beats, halfSample, true))
            continue;
        lastCrossing = quarter;
        crossings[crossingNext] = { quarter, frame };
        crossingNext = (crossingNext + 1) % crossings.size();
    }
}

void Cutter::applyStructuralChanges(bool allowGridChange) noexcept HBA_NONBLOCKING {
    if (pendingProcedure != procedure)
    {
        planner.procedureFor(pendingProcedure).reset();
        procedure = pendingProcedure;
    }

    if (allowGridChange)
        unitsPerBar = pendingUnitsPerBar;
    seed = pendingSeed;
    // Under block-time modulation the swing is the phrase's, read at its start (startPhrase).
    if (blockSettings == nullptr)
        swing = pendingSwing;
    fractureProcedure = fractureParams.procedure;
    if (performing != performanceParams.enabled) {
        performing = performanceParams.enabled;
        performanceReader->reset();
    }
}

Cutter::BlockPlanPoint Cutter::planPoint(double startUnits, const Timing& timing) const noexcept HBA_NONBLOCKING {
    BlockPlanPoint point;
    point.phraseBar = phraseBar;
    point.startUnits = startUnits;
    point.phraseStartUnits = phraseStartUnits;
    point.phraseBars = phraseBars;
    point.unitsPerBar = unitsPerBar;
    point.beatsPerBar = timing.beatsPerBar;
    point.bpm = timing.bpm;
    point.frame = planningSource.firstFrame;
    return point;
}

void Cutter::layGrid(std::int64_t bar, double beats, const Timing& timing) noexcept HBA_NONBLOCKING {
    const auto wasWarped = grid.warps(timing.beatsPerBar);
    auto bend = groove, loose = humaniseAmount;
    if (blockSettings != nullptr) {
        const auto start = std::max<double>(static_cast<double>(bar - phraseBar) * unitsPerBar, phraseStartUnits);
        planSide = blockSettings->at(planPoint(start, timing));
        bend = planSide.groove;
        loose = planSide.humanise;
    }
    // Phrase Player cuts on the beat, where a late start would leave its first drum to the beat before.
    grid.set({swing, bend, {performing ? 0 : loose, seed}, grooveLeadSeconds * timing.bpm / 60}, breakFeel.timing(),
             timing.beatsPerBar, bar);
    // The straight grid counts samples, from where the warped one has got to.
    if (cutting && wasWarped && !grid.warps(timing.beatsPerBar))
        retimeBlock(bar, beats, timing);
}

void Cutter::retimeBlock(std::int64_t bar, double beats, const Timing& timing) noexcept HBA_NONBLOCKING {
    // The rest of the block from the host's place, at its tempo; a block placed in
    // another meter, or played through a change, carries on from its own count.
    if (hasActivePlan && !blockOutlivedMeter && sameMeter(activePlan.beatsPerBar, timing.beatsPerBar))
        livePlayer.retime(samplesPerUnit(timing),
                          static_cast<double>(bar - activePlan.phraseBar) * activePlan.unitsPerBar +
                              beats * activePlan.unitsPerBar / timing.beatsPerBar - activePlan.start);
    else
        livePlayer.setSamplesPerUnit(samplesPerUnit(timing));

    // Re-timing can finish a cut early; set the effects up for the one now playing.
    if (livePlayer.currentCut() != effectsCut)
        startEffectsCut();
}

void Cutter::startPhrase(std::int64_t bar, int unitsIntoBar, const Timing& timing,
                         bool allowGridChange) noexcept HBA_NONBLOCKING {
    applyStructuralChanges(allowGridChange);

    // With block-time modulation, the phrase's length is drawn from the settings at its start.
    const CutParameters* lengths = &params;
    if (blockSettings != nullptr) {
        BlockPlanPoint point;
        point.phraseBar = bar;
        point.startUnits = point.phraseStartUnits = unitsIntoBar;
        point.unitsPerBar = unitsPerBar;
        point.beatsPerBar = timing.beatsPerBar;
        point.bpm = timing.bpm;
        point.frame = planningSource.firstFrame;
        point.phraseStart = true;
        planSide = blockSettings->at(point);
        lengths = &planSide.cut;
        // And its swing, read at its start as well, whatever the processing block size.
        swing = pendingSwing = planSide.swing;
    }
    carry.fractureOrdinal = planner.nextFractureOrdinal();
    carry.loopHeard = true;
    phraseBar = bar;
    phraseBars = planner.startPhrase(seed, bar, procedure, fractureProcedure, *lengths, performing);
    loop = {}; // a new phrase captures a new loop
    hold = {};
    LC_ASSERT(phraseBars >= 1);
    phraseStartUnits = unitsIntoBar;
    layGrid(bar, renderBeats, timing);

    cutting = true;
    phraseCompletionNotified = false;
    loopSourceUnits = 0.0;
    ++phraseIdentity;
    startPhraseReport(*phraseLog, bar, phraseBars, unitsPerBar, timing.beatsPerBar, unitsIntoBar, procedure,
                      fractureProcedure, performanceParams);
    ++phraseLog->serial;
    blockEnd = unitsIntoBar;
    planBlock (timing);
}

void Cutter::planBlock(const Timing& timing) noexcept HBA_NONBLOCKING {
    blockStart = blockEnd;
    if (performing) {
        seed = pendingSeed;
        planner.setPerformanceSeed(seed);
    }

    BlockContext context;
    context.unitsDone = blockStart;
    context.phraseUnits = static_cast<double> (phraseBars * unitsPerBar);
    context.unitsPerBar = unitsPerBar;
    context.beatsPerBar = timing.beatsPerBar;
    context.beatsPerSecond = timing.bpm / 60.0;
    context.loopCaptured = loop.captureFrame >= 0;

    // The settings this block plays: the setters', or block-time modulation's at the block's own position.
    const CutSideSettings* side = nullptr;
    if (blockSettings != nullptr) {
        planSide = blockSettings->at(planPoint(blockStart, timing));
        side = &planSide;
    }
    const auto& cutParams = side != nullptr ? side->cut : params;
    const auto& fracture = side != nullptr ? side->fracture : fractureParams;

    // A block straight after a stop's silence spins up, including after a reset.
    const auto afterSilence = tapeSilentFrame >= 0 && planningSource.firstFrame == tapeSilentFrame + 1;
    if (blockStart == phraseStartUnits && phraseLog->blockCount == 0)
        carry.tapeSpinUp = planner.spinUpDue() || afterSilence;
    const auto& performance = side != nullptr ? side->performance : performanceParams;
    const auto planned = planner.choose(context, procedure, fractureProcedure, cutParams, fracture, phraseBar,
                                        afterSilence, performing ? &performance : nullptr);
    if (planned.overflow)
        processingError = Error::planOverflow;
    const auto& cuts = planner.cuts();
    blockEnd = planned.end;

    if (queued == plans.size())
    {
        processingError = Error::planOverflow;
        return;
    }
    auto& plan = plans[(queueHead + queued) % plans.size()];
    plan.planned = planned;
    plan.count = cuts.size();
    plan.start = blockStart;
    plan.source = planningSource;
    plan.phraseBar = phraseBar;
    plan.unitsPerBar = unitsPerBar;
    plan.rush = procedure == Procedure::rush && fractureProcedure == FractureProcedure::classic;
    plan.loops = procedure == Procedure::loops && fractureProcedure == FractureProcedure::classic;
    plan.loopIntoPass = -1.0;
    plan.loopPass = plan.loops ? unitsPerBar * cutParams.loopBars : 0.0;
    if (plan.loops && cutParams.loopBars > 0.0 && !cuts.empty() && cuts.front().loopLevel == 0) {
        const auto pass = unitsPerBar * cutParams.loopBars;
        plan.loopIntoPass = std::max (0.0, blockStart - pass * std::floor ((blockStart + 1.0e-9) / pass));
    }
    // Rush's and Loops' cuts are the track, its rolls and its loops, unaccented and
    // untransformed, even while Classic's settings, which carry both, wait for their bar line.
    plan.transform = seamless(plan) || planned.usesInput() ? TransformParameters{}
                     : side != nullptr                     ? side->transform
                                                           : transformParameters;
    plan.transformSeed = seed;
    plan.fracture = fracture;
    plan.fracture.procedure = fractureProcedure;
    plan.frequency = side != nullptr ? side->frequency : frequencyParams;
    plan.resonator = side != nullptr ? side->resonator : resonatorParams;
    plan.transportEpoch = 0;
    plan.attacks = {};
    if (plan.transform.attackAlign || plan.transform.reverseChance > 0.0 || fractureProcedure != FractureProcedure::classic)
    {
        if (sourceContext != nullptr)
            if (const auto bounds = sourceContext->sourceBoundsAt (planningSource.firstFrame))
            {
                plan.transportEpoch = bounds->epoch;
                if (plan.transform.attackAlign)
                    plan.attacks.reset (planningSource.firstFrame, bounds->epoch, bounds->first, sampleRate, plan.transform.thresholdDb);
            }
    }
    const auto intoBar = blockStart - std::floor (blockStart / unitsPerBar) * unitsPerBar;
    plan.activationBar = phraseBar + static_cast<std::int64_t> (std::floor (blockStart / unitsPerBar));
    plan.beatsPerBar = timing.beatsPerBar;
    plan.activationBeat = grid.playedAt(intoBar * timing.beatsPerBar / unitsPerBar, plan.activationBar);
    const auto& comb = side != nullptr ? side->comb : combParams;
    plan.humanise = side != nullptr ? side->humanise : humaniseAmount;
    const auto committed =
        planner.commit({plan.cuts.data(), plan.cuts.size()}, fractureProcedure, side != nullptr ? side->accent : accent,
                       plan.humanise, cutParams.repeatDecay, seamless(plan) || planned.usesInput(), seed, phraseBar,
                       side != nullptr ? side->crusher : crusherParams, comb);
    plan.firstCutOrdinal = committed.firstOrdinal;
    plan.effects = committed.effects;
    plan.comb = comb;
    plan.impact = side != nullptr ? side->impact : impactParams;
    plan.impactSeed = planner.phraseImpactSeed();
    const auto place =
        appendBlockReport(*phraseLog, blockStart, planned, {plan.cuts.data(), plan.count}, fractureProcedure,
                          plan.fracture.tape, plan.firstCutOrdinal, loopSourceUnits, true);
    ++phraseLog->serial;
    plan.reportPhrase = phraseIdentity;
    plan.reportBlock = place.block;
    plan.reportFirstCut = place.firstCut;
    plan.reportCuts = place.cutCount;
    ++queued;
    maximumQueued = std::max (maximumQueued, queued);
}

void Cutter::startFractureCut(std::int64_t frame) noexcept HBA_NONBLOCKING {
    const auto index=livePlayer.currentCut();
    if(index>=livePlayer.cuts().size() || (fractureCut && *fractureCut==index))
        return;
    fractureCut=index;
    fractureBpm=renderTiming.bpm;
    fractureLayouts = livePlayer.layoutCount();
    const auto& playing=livePlayer.cuts()[index];
    FractureCutContext context;
    context.identity={activePlan.impactSeed,activePlan.phraseBar,activePlan.start,playing.logicalStart,index,livePlayer.cuts().size()};
    context.cut=playing.requested;
    context.outputFrames=playing.soundingFrames;
    const int edge = activePlan.fracture.procedure == FractureProcedure::grainCut
                         ? std::min(declickFrames, static_cast<int>(std::ceil(.0003 * sampleRate)))
                         : declickFrames;
    fractureEnvelope = {context.outputFrames, std::max(attackFrames, edge), std::max(releaseFrames, declickFrames),
                        sliceEnvelope.curve};
    context.declickFrames = declickFrames;
    context.attackFrames = attackFrames;
    context.releaseFrames = releaseFrames;
    context.curve = fractureEnvelope.curve;
    context.transportEpoch=activePlan.transportEpoch;
    context.ordinal=activePlan.firstCutOrdinal+index;
    context.source=activePlan.source;
    // The pad's motions read from the frame they start on, so each continues the track.
    const auto motion = activePlan.fracture.procedure == FractureProcedure::tapeCut && context.cut.tape != TapeMotion::cycle;
    if (motion)
        context.source.firstFrame = frame;
    const auto bounds=sourceContext!=nullptr?sourceContext->sourceBoundsAt(frame):std::nullopt;
    const auto invalid=[&](FractureState reason)
    {
        fractureReader.startCut(context);
        fractureReader.fail(reason);
    };
    if(!bounds || bounds->epoch!=activePlan.transportEpoch)
    {
        invalid(FractureState::contextUnavailable);
        return;
    }
    const auto grain=activePlan.fracture.procedure==FractureProcedure::grainCut;
    // Grain follows the track through each subdivision. Only a backwards repeat
    // reaches back to the beat's opening slice, which Live has already heard.
    if (grain)
        context.source.firstFrame = frame;
    const auto origin = context.source.firstFrame;
    if (origin < bounds->first || (bounds->end && origin >= *bounds->end)) {
        invalid(FractureState::sourceLost);
        return;
    }
    context.source.frameCount = bounds->end.value_or(std::numeric_limits<std::int64_t>::max()) - origin;
    std::int64_t required = std::max(context.outputFrames, 1);
    if (!grain) {
        TapeTrajectory trajectory;
        const auto speeds = tapeCurveFor(activePlan.fracture.tape, context.cut.tape, context.ordinal);
        trajectory.start(speeds.from, speeds.to, context.outputFrames, speeds.curve);
        required = trajectory.sourceFrames();
    }
    // A transform would move a motion's read off the track, and its joins would splice.
    if (motion)
    {
        transforms.reason = TransformReason::off;
        fractureReader.startCut (context);
        return;
    }
    const auto& transform=activePlan.transform;
    auto reverse=fractureDraw(context.identity,0x4652455645525345ULL)<transform.reverseChance;
    const auto eligible=[&](std::int64_t start,std::int64_t count)
    {
        return start>=bounds->first && (!bounds->end || (start<*bounds->end && count<=*bounds->end-start))
            && livePlayer.sourceAvailable({activePlan.source.epoch,start,count});
    };
    auto selectedStart = grain && reverse ? activePlan.source.firstFrame : origin;
    auto transformReady=true;
    if(transform.attackAlign)
    {
        transformReady=false;
        transforms.reason=TransformReason::analysisError;
        if(onsetDetector!=nullptr)
        {
            if (grain)
                activePlan.attacks.reset(selectedStart, bounds->epoch, bounds->first, sampleRate,
                                         transform.thresholdDb);
            const auto state=activePlan.attacks.update(*onsetDetector,bounds->end);
            if(state==AttackCandidates::State::ready)
            {
                if(const auto chosen=activePlan.attacks.nearestEligible(required,eligible))
                {
                    selectedStart=chosen->sourceStart;
                    transformReady=true;
                }
                else transforms.reason=activePlan.attacks.count()==0?TransformReason::noAttack:TransformReason::sourceIncomplete;
            }
            else transforms.reason=state==AttackCandidates::State::pending?TransformReason::searchPending:TransformReason::analysisError;
        }
    }
    if (transformReady && (reverse || transform.attackAlign) && !eligible(selectedStart, required)) {
        transformReady=false;
        transforms.reason=TransformReason::sourceIncomplete;
    }
    if(transformReady)
    {
        context.reverse=reverse;
        if (transform.attackAlign || reverse) {
            context.source.firstFrame=selectedStart;
            context.source.frameCount=required;
            context.completeSource = true;
            ++transforms.eligible;
            transforms.attackAligned+=transform.attackAlign?1:0;
            transforms.reversed+=reverse?1:0;
            transforms.lastSourceStart=context.source.firstFrame;
            transforms.reason=TransformReason::applied;
            transformedActivation = activations;
            transformedCut = index;
            transformedSource = context.source.firstFrame;
            transformedReversed = reverse;
        } else
            transforms.reason = TransformReason::off;
    }
    else ++transforms.ineligible;
    fractureReader.startCut(context);
}

void Cutter::feelBeat() noexcept HBA_NONBLOCKING {
    PerformanceReader::Feel feel;
    const Humanise humanise{activePlan.humanise, seed};
    if (!grid.bent() && humanise.amount <= 0) {
        performanceReader->follow(feel);
        return;
    }
    const auto perUnit = activePlan.beatsPerBar / activePlan.unitsPerBar;
    const auto bars = std::floor(activePlan.start / activePlan.unitsPerBar);
    const auto start = (activePlan.start - bars * activePlan.unitsPerBar) * perUnit;
    const auto eighth = (activePlan.planned.end - activePlan.start) * perUnit / static_cast<double>(feel.kEighths);
    const auto place = [&](std::size_t i) noexcept HBA_NONBLOCKING {
        return grid.readAt(start + static_cast<double>(i) * eighth);
    };
    const auto from = place(0), length = place(feel.kEighths) - from;
    const auto inBar = activePlan.phraseBar + static_cast<std::int64_t>(bars);
    const auto first = static_cast<std::uint64_t>(std::llround(start / eighth));
    for (std::size_t i = 1; i < feel.kEighths; ++i) {
        const auto at = place(i);
        feel.place[i] = (at - from + humanise.delay(inBar, first + i, place(i + 1) - at)) / length;
        feel.gain[i] = humanise.gain(inBar, first + i);
    }
    performanceReader->follow(feel);
}

void Cutter::renderPerformance(float& left, float& right, std::int64_t bar, double beats) noexcept HBA_NONBLOCKING {
    const auto& move = activePlan.planned.move;
    // Follow the grid as it plays and only re-time the part of a gate not already heard.
    if (performanceAge == 0 || performanceFrames == 0) {
        const auto remaining = [&](double at) noexcept HBA_NONBLOCKING {
            const auto distance = physicalDistance(at, bar, beats, renderTiming);
            return static_cast<int>(std::lround(distance / renderBeatsPerSample));
        };
        performanceFrames = performanceAge + std::max(1, remaining(activePlan.planned.end));
        if (performanceAge == 0 || performanceAge < performanceGate) {
            const auto& cut = activePlan.cuts.front();
            const auto closes = activePlan.start + cut.units * cut.gate;
            performanceGate = cut.gate >= 1 ? performanceFrames : performanceAge + std::max(0, remaining(closes));
        }
    }
    cursor.serial = playedTotal;
    cursor.performance = true;
    cursor.age = performanceAge;
    cursor.frames = performanceFrames;
    cursor.gateFrames = performanceGate;
    cursor.shaped = move.active;
    float gain = 1;
    if (move.active) {
        cursor.gesture = static_cast<std::uint8_t>(move.mode);
        cursor.curve = static_cast<std::uint8_t>(sliceEnvelope.curve);
        cursor.attackFrames = attackFrames;
        cursor.releaseFrames = releaseFrames;
        // An open beat already joins the next one on the track. Only a shortened gate needs a new edge.
        if (performanceGate < performanceFrames)
            cursor.releaseFrames =
                std::max(std::max(releaseFrames, declickFrames), static_cast<int>(std::ceil(.0003 * sampleRate)));
        gain = lc::sliceEnvelope(cursor.age, cursor.attackFrames, cursor.releaseFrames, performanceGate,
                                 sliceEnvelope.curve);
    }
    if (performanceAge == 0)
        feelBeat();
    const auto played =
        performanceReader->processShaped({left, right}, move, performanceAge++, performanceFrames, gain, declickFrames);
    left = played.left;
    right = played.right;
    if (performanceReader->flips() != reportedFlips)
        reportFlip();
}

void Cutter::reportFlip() noexcept HBA_NONBLOCKING {
    reportedFlips = performanceReader->flips();
    if (activePlan.reportPhrase != phraseIdentity || activePlan.reportBlock < 0)
        return;
    auto& block = phraseLog->blocks[static_cast<std::size_t>(activePlan.reportBlock)];
    block.drumCount = 0;
    for (const auto& slice : performanceReader->flipped())
        block.drums[block.drumCount++] = {static_cast<float>(slice.start) / static_cast<float>(performanceFrames),
                                          slice.drum};
}

void Cutter::renderSource(std::int64_t frame, float& left, float& right,
                          bool advanceBySamples) noexcept HBA_NONBLOCKING {
    if (activePlan.planned.usesInput()) {
        startImpactCut();
        noteCutStart(frame);
        livePlayer.advanceFrame(advanceBySamples);
        return;
    }
    if(activePlan.fracture.procedure==FractureProcedure::classic)
    {
        // The player lays a block out in samples from its first frame, but the next
        // block begins on the musical grid, which can fall a frame later when a bar
        // isn't a whole number of samples. Between them, a Rush block plays the
        // input: its track itself, or the next bar's track a frame early, at the
        // splice its roll ends on. Other blocks keep their silent frame.
        if (((activePlan.rush && livePlayer.cuts().size() >= 2) || loopsReplay (activePlan)) && livePlayer.currentCut() != rushCut)
        {
            // A join inside a roll or a Loops replay, or its run-on: the cut before runs on from its end.
            rushJoin = livePlayer.tail (rushCut, livePlayer.cuts()[rushCut].size);
            joinOverJump = rushJump.has_value();
            rushJoinAge = 0;
            rushJoinFrame = frame;
            rushCut = livePlayer.currentCut();
        }
        // A Loops replay block plays its last cut on, the loop's continuation, until the next block.
        if (activePlan.loops && livePlayer.currentCut() >= livePlayer.cuts().size() && ! livePlayer.cuts().empty()
            && livePlayer.cuts().back().requested.loopLevel > 0)
        {
            if (! loopRunOn)
                loopRunOn = livePlayer.tail (livePlayer.cuts().size() - 1, livePlayer.cuts().back().size);
            left = right = 0.0f;
            if (loopRunOn && ! loopRunOn->next (livePlayer, left, right))
                loopRunOn.reset();
            return;
        }
        if (seamless (activePlan) && livePlayer.currentCut() >= livePlayer.cuts().size())
        {
            if (const auto input = livePlayer.rawFrame (frame))
            {
                left = input->left;
                right = input->right;
            }
            return;
        }
        // Classic 1-sample rounding gap at a block's end: run the last full-gate cut on across the gap instead of
        // emitting a 1-sample zero notch.
        if (!seamless(activePlan) && livePlayer.currentCut() >= livePlayer.cuts().size()) {
            left = right = 0.0f;
            if (!livePlayer.cuts().empty()) {
                const auto lastIndex = livePlayer.cuts().size() - 1;
                const auto& last = livePlayer.cuts()[lastIndex];
                if (!last.transformed && last.soundingFrames >= last.size && last.playable >= last.size &&
                    releaseFrames == 0) {
                    if (!classicRunOn)
                        classicRunOn = livePlayer.tail(lastIndex, last.size);
                    if (classicRunOn && !classicRunOn->next(livePlayer, left, right))
                        classicRunOn.reset();
                    classicLastSounding = classicRunOn.has_value();
                    return;
                }
            }
            classicLastSounding = false;
            return;
        }
        // Intra-block Classic cut boundary: raised-cosine overlap crossfade over declickFrames.
        if (!seamless(activePlan) && classicActivation == activations && livePlayer.currentCut() != classicCut &&
            classicCut < livePlayer.cuts().size()) {
            if (declickFrames > 0) {
                const auto& prev = livePlayer.cuts()[classicCut];
                const auto& incoming = livePlayer.cuts()[livePlayer.currentCut()];
                const bool prevSounding = classicLastSounding && !prev.transformed &&
                                          prev.soundingFrames >= classicCutNextAge &&
                                          prev.playable >= classicCutNextAge && releaseFrames == 0;
                const int crossFrames = std::min(declickFrames, std::max(1, incoming.size));
                if (prevSounding) {
                    if (auto t = livePlayer.tail(classicCut, classicCutNextAge)) {
                        spliceTail = t;
                        spliceTailAge = 0;
                        spliceTailFrames = crossFrames;
                        spliceTailAdditive = (attackFrames > 0);
                    }
                } else if (attackFrames == 0) {
                    LivePlayer::Tail silence;
                    silence.source = livePlayer.sourceAtFrame(frame);
                    silence.ll = silence.lr = silence.rl = silence.rr = 0.0f;
                    spliceTail = silence;
                    spliceTailAge = 0;
                    spliceTailFrames = crossFrames;
                    spliceTailAdditive = false;
                }
            }
            classicCut = livePlayer.currentCut();
            classicCutNextAge = livePlayer.currentCutAge();
        }
        selectTransform(frame);
        startImpactCut();
        noteCutStart(frame);
        if (!seamless(activePlan) && livePlayer.currentCut() < livePlayer.cuts().size()) {
            const auto& cut = livePlayer.cuts()[livePlayer.currentCut()];
            const int ageBefore = livePlayer.currentCutAge();
            const int sounding = cut.transformed ? std::min(cut.soundingFrames, cut.size) : cut.playable;
            classicLastSounding = ageBefore < sounding && !cut.transformed && releaseFrames == 0;
            classicCut = livePlayer.currentCut();
            classicCutNextAge = ageBefore + 1;
            // If this cut became transformed after a splice tail was armed, LivePlayer already fades it in itself.
            if (cut.transformed && spliceTail) {
                if (spliceTail->ll == 0.0f && spliceTail->rr == 0.0f)
                    spliceTail.reset();
                else
                    spliceTailAdditive = true;
            }
        }
        livePlayer.renderFrame(left,right,advanceBySamples);
        return;
    }
    startFractureCut(frame);
    noteCutStart(frame);
    // The player lays a block out in samples from its first frame, but the next
    // block begins on the musical grid, which can fall a frame later when a bar
    // isn't a whole number of samples. Between them, the pad's Tape runs its last
    // motion on, as its trajectory already defines: a play or a landed spin-up stays
    // on the track and a stop holds its silence. Classic's cuts end faded, and
    // keep their silent frame.
    if (livePlayer.currentCut() >= livePlayer.cuts().size() && activePlan.fracture.procedure == FractureProcedure::tapeCut
        && activePlan.fracture.tape.layout == FractureParameters::Tape::Layout::stops)
    {
        if (! tapeRunOn)
            tapeRunOn = fractureReader.tail();
        left = right = 0.0f;
        if (tapeRunOn && ! tapeRunOn->next (livePlayer, left, right))
            tapeRunOn.reset();
        return;
    }
    const auto age=livePlayer.currentCutAge();
    const auto sounding=livePlayer.currentSoundingFrames();
    // Only a new layout retargets Tape: an actual BPM value change, or the host's place moving the block
    // (LivePlayer::retime). A one-frame musical gate rounding change at a host boundary is not a tempo edit.
    if (std::abs(fractureBpm - renderTiming.bpm) > 0 || fractureLayouts != livePlayer.layoutCount()) {
        fractureReader.retimeTape(age,std::max(sounding-age,0));
        fractureBpm=renderTiming.bpm;
        fractureLayouts = livePlayer.layoutCount();
    }
    const auto& diagnostics=fractureReader.diagnostics();
    if(sourceContext!=nullptr && diagnostics.source.frameCount>0)
    {
        // Historical PCM outlives its original callback metadata. Query the
        // current original render context, whose epoch bounds still describe
        // the entire frozen source; never require a retired metadata lookup.
        const auto bounds=sourceContext->sourceBoundsAt(frame);
        if(!bounds || bounds->epoch!=diagnostics.transportEpoch || diagnostics.source.firstFrame<bounds->first)
            fractureReader.fail(FractureState::sourceLost);
        else if (activePlan.fracture.procedure == FractureProcedure::grainCut && bounds->end) {
            const bool fixed = transformedActivation == activations && transformedCut == livePlayer.currentCut();
            const auto needed = fixed ? diagnostics.source.frameCount : static_cast<std::int64_t>(age) + 1;
            if (needed > *bounds->end - diagnostics.source.firstFrame)
                fractureReader.fail(FractureState::sourceLost);
        }
    }
    if(fractureReader.process(livePlayer,age,sounding,left,right))
        startImpactCut();
    livePlayer.advanceFrame(advanceBySamples);
}

void Cutter::activatePlans(std::int64_t bar, double beats, double halfSample,
                           const Timing& timing) noexcept HBA_NONBLOCKING {
    while (queued > 0)
    {
        const auto& next = plans[queueHead];
        if (next.activationBar > bar || (next.activationBar == bar && ! reached (next.activationBeat, beats, halfSample, seamless (next))))
            return;
        // A Tape stop or spin-up the new block cuts short, as tempo automation
        // can, fades out under it over 5 ms instead of splicing.
        // The bar line after a roll: its last cut runs on under the downbeat, unless
        // its run-on began that already.
        // So do a Loops replay's, and a Loops track's into a replay, at every pass boundary.
        const auto loopsJoin = hasActivePlan && activePlan.loops && (loopsReplay (activePlan) || loopsReplay (next));
        if (!switchTailCaptured && hasActivePlan && ((activePlan.rush && livePlayer.cuts().size() >= 2) || loopsJoin) &&
            rushCut < livePlayer.cuts().size()) {
            rushJoin = rushSound (renderCursor - 1);
            joinOverJump = rushJump.has_value();
            rushJoinAge = 0;
            rushJoinFrame = renderCursor - 1;
        }
        if (hasActivePlan && ! tapeRunOn && activePlan.fracture.procedure == FractureProcedure::tapeCut
            && livePlayer.currentCut() < livePlayer.cuts().size() && fractureCut && *fractureCut == livePlayer.currentCut()
            && fractureReader.motionUnfinished())
        {
            tapeTail = fractureReader.tail();
            tapeTailAge = 0;
        }
        const bool classicToClassic =
            hasActivePlan && !switchTailCaptured && !activePlan.planned.usesInput() && !next.planned.usesInput() &&
            activePlan.fracture.procedure == FractureProcedure::classic && !seamless(activePlan) &&
            next.fracture.procedure == FractureProcedure::classic && !seamless(next);
        if (classicToClassic && declickFrames > 0) {
            std::optional<LivePlayer::Tail> outTail;
            if (classicRunOn)
                outTail = classicRunOn;
            else if (classicLastSounding && classicActivation == activations && classicCut < livePlayer.cuts().size())
                outTail = livePlayer.tail(classicCut, classicCutNextAge);
            if (outTail) {
                spliceTail = outTail;
                spliceTailAge = 0;
                spliceTailFrames = declickFrames;
                spliceTailAdditive = (attackFrames > 0);
            } else if (!classicLastSounding && attackFrames == 0) {
                LivePlayer::Tail silence;
                silence.source = livePlayer.sourceAtFrame(planningSource.firstFrame);
                silence.ll = silence.lr = silence.rl = silence.rr = 0.0f;
                spliceTail = silence;
                spliceTailAge = 0;
                spliceTailFrames = declickFrames;
                spliceTailAdditive = false;
            }
        }
        switchTailCaptured = false;
        activePlan = next;
        performanceAge = 0;
        ++activations;
        // A Rush block reads from the frame it starts on, so its first cut is the
        // input itself. Where a bar line or a beat falls exactly half a sample
        // between two frames, a block can activate a frame after it was planned.
        if (activePlan.rush)
            activePlan.source = planningSource;
        if (activePlan.loops)
            startLoopsBlock (timing);
        loopRunOn.reset();
        classicRunOn.reset();
        classicActivation = activations;
        classicCut = 0;
        classicCutNextAge = 0;
        classicLastSounding = false;
        rushCut = 0;
        queueHead = (queueHead + 1) % plans.size();
        --queued;
        hasActivePlan = true;
        blockOutlivedMeter = false;
        // How far this frame lies past the block's place, so each of its cuts starts on the frame nearest its own
        // (a swung block follows its places sample by sample instead: renderSwung).
        const auto lead = grid.warps(timing.beatsPerBar)
                              ? 0.0
                              : (static_cast<double>(bar - activePlan.activationBar) * timing.beatsPerBar + beats -
                                 activePlan.activationBeat) *
                                    activePlan.unitsPerBar / timing.beatsPerBar;
        livePlayer.startBlock({activePlan.cuts.data(), activePlan.count}, samplesPerUnit(timing), activePlan.source,
                              lead);
        if (spliceTail && spliceTailAge == 0 && !livePlayer.cuts().empty())
            spliceTailFrames = std::min(spliceTailFrames, std::max(1, livePlayer.cuts()[0].size));
        // Every block counts its cuts' elapsed units across re-times, each stretch at the tempo it played at, so
        // its cuts stay on their grid points through tempo automation (as the phrase report places them).
        livePlayer.setExactRetime(true);
        // A block that starts late (planned at a meter change, after its place had passed) is laid out from the
        // host's place on this frame, not on whichever frame the next render context starts: the same in any blocks.
        // One placed in another meter counts its place differently from the host and carries on from its own count.
        if (!grid.warps(timing.beatsPerBar) && sameMeter(activePlan.beatsPerBar, timing.beatsPerBar))
            livePlayer.retime(samplesPerUnit(timing), lead);
        const auto& fx = activePlan.effects;
        bitCrusher.setBlock (fx[0], fx[1], fx[2], fx[3]);
        combFilter.setBlock (activePlan.comb, fx[4], fx[5]);
        if (activePlan.planned.usesInput())
            fractureReader.setParameters({});
        else
            fractureReader.setParameters(activePlan.fracture);
        routeRack.setParameters ({ activePlan.impact, activePlan.frequency, activePlan.resonator });
        impactCut.reset();
        fractureCut.reset();
        fractureBpm = 0;
        tapeRunOn.reset();
        startEffectsCut();
    }
}

double Cutter::physicalDistance(double phraseUnits, std::int64_t bar, double beats,
                                const Timing& timing) const noexcept HBA_NONBLOCKING {
    const auto bars = std::floor (phraseUnits / activePlan.unitsPerBar);
    const auto logicalBeat = (phraseUnits - bars * activePlan.unitsPerBar) * timing.beatsPerBar / activePlan.unitsPerBar;
    const auto inBar = activePlan.phraseBar + static_cast<std::int64_t>(bars);
    return static_cast<double>(inBar - bar) * timing.beatsPerBar + grid.playedAt(logicalBeat, inBar) - beats;
}

void Cutter::renderSwung(float& left, float& right, std::int64_t bar, double beats, double beatsPerSample, double reach,
                         const Timing& timing, std::int64_t renderedExclusiveEnd) noexcept HBA_NONBLOCKING {
    // Inverse-map the half-sample lookahead (short of the loop's end) too: the decision follows musical
    // progress, not accumulated samples divided by a later tempo.
    const auto near = grid.placeAt(beats + reach, bar);
    const auto units = static_cast<double> (bar - activePlan.phraseBar) * activePlan.unitsPerBar + near * activePlan.unitsPerBar / timing.beatsPerBar;
    livePlayer.advanceToUnits (units - activePlan.start);
    if (livePlayer.currentCut() != effectsCut)
        startEffectsCut();
    if (livePlayer.currentCut() < livePlayer.cuts().size())
    {
        const auto& cut = livePlayer.cuts()[livePlayer.currentCut()];
        const auto start = activePlan.start + cut.logicalStart;
        const auto toEnd = physicalDistance (start + cut.units, bar, beats, timing);
        const auto toGate = physicalDistance (start + cut.units * cut.gate, bar, beats, timing);
        livePlayer.retimeMusicalCut (static_cast<int> (std::lround (toEnd / beatsPerSample)), static_cast<int> (std::lround (toGate / beatsPerSample)), renderedExclusiveEnd);
    }
    renderSource (renderedExclusiveEnd-1,left,right,false);
}

void Cutter::selectTransform(std::int64_t frame) noexcept HBA_NONBLOCKING {
    const auto index = livePlayer.currentCut();
    if (index >= livePlayer.cuts().size() || livePlayer.cuts()[index].transformDecided)
        return;
    const auto& parameters = activePlan.transform;
    const auto ineligible = [&] (TransformReason reason)
    {
        ++transforms.ineligible;
        transforms.reason = reason;
        livePlayer.markCurrentTransformDecided();
    };
    if (! parameters.attackAlign && parameters.reverseChance <= 0.0)
    {
        transforms.reason = TransformReason::off;
        livePlayer.markCurrentTransformDecided();
        return;
    }
    const auto& cut = livePlayer.cuts()[index];
    if (livePlayer.currentSoundingFrames() <= 0)
    {
        ineligible (TransformReason::silentCut);
        return;
    }
    const auto required = requiredSourceFrames (livePlayer.currentSoundingFrames(), cut.rate, activePlan.source.frameCount);
    if (! required)
    {
        ineligible (TransformReason::tooLong);
        return;
    }
    const auto bounds = sourceContext != nullptr ? sourceContext->sourceBoundsAt (frame) : std::nullopt;
    if (! bounds || bounds->epoch != activePlan.transportEpoch || (parameters.attackAlign && onsetDetector == nullptr))
    {
        ineligible (TransformReason::analysisError);
        return;
    }
    const auto eligible = [&] (std::int64_t start, std::int64_t count)
    {
        return start >= bounds->first && (! bounds->end || (start < *bounds->end && count <= *bounds->end - start))
            && livePlayer.sourceAvailable ({ activePlan.source.epoch, start, count });
    };
    auto sourceStart = activePlan.source.firstFrame;
    if (parameters.attackAlign)
    {
        const auto state = activePlan.attacks.update (*onsetDetector, bounds->end);
        if (state != AttackCandidates::State::ready)
        {
            ineligible (state == AttackCandidates::State::pending ? TransformReason::searchPending : TransformReason::analysisError);
            return;
        }
        const auto chosen = activePlan.attacks.nearestEligible (*required, eligible);
        if (! chosen)
        {
            ineligible (activePlan.attacks.count() == 0 ? TransformReason::noAttack : TransformReason::sourceIncomplete);
            return; // Attack Align also conditions reverse eligibility.
        }
        sourceStart = chosen->sourceStart;
    }
    else if (! eligible (sourceStart, *required))
    {
        ineligible (TransformReason::sourceIncomplete);
        return;
    }

    // Independent, stateless decision. Neither planning nor activation consumes
    // a draw from the legacy musical/effect RNG, including ineligible cuts.
    const auto hash = mix64(
        static_cast<std::uint64_t>(activePlan.phraseBar) ^
        (static_cast<std::uint64_t>(activePlan.transformSeed) << 32) ^ std::bit_cast<std::uint64_t>(activePlan.start) ^
        (std::bit_cast<std::uint64_t>(cut.logicalStart) * 0x9e3779b97f4a7c15ULL) ^ 0xd6e8feb86659fd93ULL);
    const auto reverse = parameters.reverseChance >= 1.0
                      || static_cast<double> (hash >> 11) * 0x1p-53 < parameters.reverseChance;
    if ((parameters.attackAlign || reverse)
        && ! livePlayer.setCurrentTransform ({ activePlan.source.epoch, sourceStart, *required }, reverse))
    {
        processingError = Error::sourceUnavailable;
        ineligible (TransformReason::sourceLost);
        return;
    }
    livePlayer.markCurrentTransformDecided();
    if (parameters.attackAlign || reverse) {
        transformedActivation = activations;
        transformedCut = index;
        transformedSource = sourceStart;
        transformedReversed = reverse;
    }
    ++transforms.eligible;
    transforms.attackAligned += parameters.attackAlign ? 1 : 0;
    transforms.reversed += reverse ? 1 : 0;
    transforms.lastSourceStart = sourceStart;
    transforms.reason = parameters.attackAlign || reverse ? TransformReason::applied : TransformReason::eligibleForward;
}

void Cutter::startEffectsCut() noexcept HBA_NONBLOCKING {
    // Set up the effects for the cut that plays next, so their state always
    // matches it. Once a block's cuts run out they keep the last cut's settings.
    effectsCut = livePlayer.currentCut();

    if (effectsCut < livePlayer.cuts().size())
    {
        bitCrusher.startCut (effectsCut, livePlayer.cuts().size());
        combFilter.startCut (effectsCut, livePlayer.cuts().size());
    }
}

void Cutter::startImpactCut() noexcept HBA_NONBLOCKING {
    const auto index = livePlayer.currentCut();
    if (index >= livePlayer.cuts().size() || (impactCut && *impactCut == index))
        return;
    impactCut = index;
    const auto& cut = livePlayer.cuts()[index];
    // Classic effects may prepare the next cut on the previous sample. Impact
    // instead triggers here, after swing/tempo have selected the actual cut and
    // before its first rendered sample. Its identity never uses buffer offsets.
    const CutIdentity id { activePlan.impactSeed,activePlan.phraseBar,activePlan.start,
                           cut.logicalStart,index,livePlayer.cuts().size() };
    frequencySelected = activePlan.frequency.enabled && (activePlan.frequency.chance >= 1
                     || fractureDraw(id,0x4652455155454e43ULL) < activePlan.frequency.chance);
    routeRack.startCut ({ id, frequencySelected });
}

void Cutter::noteCutStart(std::int64_t frame) noexcept HBA_NONBLOCKING {
    const auto index = livePlayer.currentCut();
    const auto& playing = livePlayer.cuts();
    if (index >= playing.size())
        return;
    const auto& cut = playing[index];
    const auto family = activePlan.fracture.procedure;
    const auto transformed = transformedActivation == activations && transformedCut == index;
    const auto motion = family == FractureProcedure::tapeCut && cut.requested.tape != TapeMotion::cycle;
    const int age = livePlayer.currentCutAge();
    const bool starts = age == 0 && !(notedActivation == activations && notedCut == index);
    if (!activePlan.planned.usesInput()) {
        const bool classic = family == FractureProcedure::classic;
        const auto env = classic ? livePlayer.currentEnvelope() : fractureEnvelope;
        const int gate = classic       ? env.frames
                         : transformed ? std::min(env.frames, cut.soundingFrames)
                                       : cut.soundingFrames;
        // Swing recalculates the remaining duration every sample. A gate already closed stays where it closed.
        if (starts)
            closedGate = -1;
        if (closedGate < 0 && gate <= age)
            closedGate = gate;
        cursor.serial = playedTotal + (starts ? 1U : 0U);
        cursor.age = age;
        cursor.frames = cut.size;
        cursor.gateFrames = std::min(cut.size, closedGate >= 0 ? closedGate : gate);
        cursor.repeat = static_cast<int>(cut.index);
        cursor.shaped = !motion && cut.requested.fade && !seamless(activePlan);
        if (cursor.shaped) {
            cursor.curve = static_cast<std::uint8_t>(env.curve);
            cursor.attackFrames = env.attack;
            cursor.releaseFrames = env.release;
        }
    }
    if (!starts)
        return;
    notedActivation = activations;
    notedCut = index;
    PlayedCut played;
    played.outputFrame = frame;
    const auto followsTrack = motion || family == FractureProcedure::grainCut;
    played.sourceFrame = transformed ? transformedSource : followsTrack ? frame : activePlan.source.firstFrame;
    played.rate = family == FractureProcedure::classic
                      ? cut.rate
                      : cutRate(cut.requested, cut.index, family, activePlan.fracture.tape,
                                activePlan.firstCutOrdinal + cut.index);
    played.reversed = transformed && transformedReversed;
    played.ll = cut.leftToLeft;
    played.lr = cut.leftToRight;
    played.rl = cut.rightToLeft;
    played.rr = cut.rightToRight;
    played.gateFrames = cut.soundingFrames;
    played.frames = cut.size;
    played.phraseBar = activePlan.phraseBar;
    played.blockStart = activePlan.start;
    played.start = activePlan.start;
    for (std::size_t c = 0; c < cut.index && c < activePlan.count; ++c)
        played.start += activePlan.cuts[c].units;
    played.cut = static_cast<std::uint16_t>(cut.index);
    (*playedCuts)[static_cast<std::size_t>(playedTotal % playedCutCapacity)] = played;
    ++playedTotal;

    // The phrase's report: it has started, and a transform moved or reversed its read.
    if (activePlan.reportPhrase != phraseIdentity || activePlan.reportBlock < 0 ||
        cut.index >= static_cast<std::size_t>(activePlan.reportCuts))
        return;
    auto& logged = phraseLog->cuts[static_cast<std::size_t>(activePlan.reportFirstCut) + cut.index];
    const auto aligned = transformed && activePlan.transform.attackAlign;
    logged.flags = static_cast<std::uint8_t>(logged.flags | lc::kCutStarted | (played.reversed ? lc::kCutReversed : 0) |
                                             (aligned ? lc::kCutAligned : 0));
    if (transformed && family == FractureProcedure::grainCut)
        logged.flags &= static_cast<std::uint8_t>(~lc::kCutLive);
    if (aligned || (transformed && family == FractureProcedure::grainCut))
        logged.source = static_cast<float>(activePlan.start +
                                           static_cast<double>(played.sourceFrame - activePlan.source.firstFrame) /
                                               samplesPerUnit(renderTiming));
}

std::uint8_t Cutter::phraseProcedure() const noexcept HBA_NONBLOCKING { return phraseLog->procedure; }

std::uint32_t Cutter::reportSerial() const noexcept HBA_NONBLOCKING { return phraseLog->serial; }

void Cutter::reportPhrase(lc::PhraseReport& report) const noexcept HBA_NONBLOCKING {
    report = *phraseLog;
    if (!cutting) {
        report.bars = 0;
        report.blockCount = 0;
        report.cutCount = 0;
    }
}

double Cutter::renderPhrasePosition() const noexcept HBA_NONBLOCKING {
    if (!cutting)
        return 0.0;
    const auto position = renderPosition();
    const auto beats = std::clamp(position.beatsIntoBar, 0.0, renderTiming.beatsPerBar);
    return static_cast<double>((position.bar - phraseBar) * unitsPerBar) +
           grid.placeAt(beats, position.bar) * unitsPerBar / renderTiming.beatsPerBar;
}

std::optional<Cutter::PlayedCut> Cutter::playedCut(std::uint64_t n) const noexcept HBA_NONBLOCKING {
    if (n >= playedTotal || playedTotal - n > playedCutCapacity)
        return std::nullopt;
    return (*playedCuts)[static_cast<std::size_t>(n % playedCutCapacity)];
}

} // namespace livecut::engine
