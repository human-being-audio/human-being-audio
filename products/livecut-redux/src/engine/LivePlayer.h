// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "engine/Cut.h"
#include "engine/AudioHistory.h"
#include "engine/StretchVoice.h"

#include <lc/slice_envelope.h>

#include <array>
#include <span>
#include <memory>
#include <optional>

namespace livecut::engine
{

// Livecut's slice envelope at sample `t` of a cut `length` samples long: smooth raised-cosine
// attack and release over `fade` samples (0 returns 1.0 everywhere with no zero-sample notch).
inline float fadeEnvelope(int t, int fade, int length) noexcept HBA_NONBLOCKING {
    return lc::sliceEnvelope(t, fade, fade, length, lc::SliceCurve::smooth);
}

// How many samples of a pitched cut can sound before its read head overtakes
// the recording. The cut starts once `recorded` samples of its block have been
// recorded, and at time t it reads samples floor(t * rate) and floor(t * rate) + 1.
int playableSamples(int length, double rate, int recorded, int capacity) noexcept HBA_NONBLOCKING;

// Plays one block of cuts on a live stereo input. The first cut plays the
// input as it arrives and each later cut replays the block from its start,
// so cutting adds no latency.
class LivePlayer
{
public:
    struct PlayingCut
    {
        int start = 0;    // samples after the block starts
        int size = 0;     // samples until the next cut starts
        int playable = 0; // samples that sound before the gate closes
        int soundingFrames = 0; // physical musical gate, independent of classic availability
        bool transformDecided = false;
        bool transformed = false; // a transform reads it (setCurrentTransform)
        double units = 0.0;
        double logicalStart = 0.0;
        double gate = 1.0;
        bool pitched = false;    // read faster or slower for its pitch
        double rate = 1.0;       // source frames an output frame
        bool stretched = false;  // a StretchVoice plays it at `rate` and `pitchRatio`
        double pitchRatio = 1.0; // a stretched cut's own
        float leftToLeft = 1.0f, leftToRight = 0.0f, rightToLeft = 0.0f, rightToRight = 1.0f;
        Cut requested;
        std::size_t index = 0; // its place in the block's cuts as planned (a cut too short for a sample is left out)
    };

    // Declares the classic source extent and retains retainedFrames of history
    // (the Cutter's 24 s budget); 0 retains eight such extents plus two guards.
    void prepare(int capacity, std::size_t retainedFrames = 0, double sampleRate = 48000.0);

    void setFadeSamples(int samples) noexcept HBA_NONBLOCKING;
    void setSliceEnvelope(int declickSamples, int attackSamples, int releaseSamples,
                          lc::SliceCurve curve) noexcept HBA_NONBLOCKING;
    // When true (Cutter), untransformed full-length cuts leave boundary de-clicking to the caller's overlap
    // crossfade while gated or transformed cuts still apply de-click micro-fades directly.
    void setCrossfadeBoundaries(bool enabled) noexcept HBA_NONBLOCKING { crossfadeBoundaries = enabled; }

    // Starts a block on the next frame, which lies `lead` units past the block's place on the host's timeline
    // (within half a frame either way). Every cut starts on the frame nearest its own place, the earlier at an exact
    // tie, as a block starts; the sizes add up to the block's length exactly. The first cut plays the input live, so
    // it honours only a pitch below the original.
    void startBlock(std::span<const Cut> cuts, double samplesPerUnit) noexcept HBA_NONBLOCKING;
    void startBlock(std::span<const Cut> cuts, double samplesPerUnit, SourceRegion source,
                    double lead = 0.0) noexcept HBA_NONBLOCKING;

    // Raw ingestion and rendering are separate: a delayed renderer (Studio's
    // look-ahead) addresses an explicit older frame without ingesting that audio twice.
    SourceRegion sourceAtFrame(std::int64_t frame) const noexcept HBA_NONBLOCKING;
    SourceRegion sourceForNextFrame() const noexcept HBA_NONBLOCKING;
    bool ingestFrame(float left, float right) noexcept HBA_NONBLOCKING;
    // Rendering goes no further than `frame`. A stretched cut reads ahead of its place, and in Studio the frames after
    // the one being rendered are already here: without this it would play differently from Live.
    void renderingFrame(std::int64_t frame) noexcept HBA_NONBLOCKING { rendering = frame; }
    void renderFrame(float& left, float& right, bool advanceBySamples = true) noexcept HBA_NONBLOCKING;
    void advanceFrame(bool advanceBySamples = true) noexcept HBA_NONBLOCKING;
    struct Envelope {
        int frames = 0, attack = 0, release = 0;
        lc::SliceCurve curve = lc::SliceCurve::smooth;
    };
    // The same gate, source limit and fades used by renderFrame, before the playhead advances.
    Envelope currentEnvelope() const noexcept HBA_NONBLOCKING;
    int currentCutAge() const noexcept HBA_NONBLOCKING { return position; }
    void resetSource() noexcept HBA_NONBLOCKING;
    void resetRendering() noexcept HBA_NONBLOCKING;
    std::optional<StereoFrame> readSourceFrame(double relativeFrame) const noexcept HBA_NONBLOCKING;
    std::optional<StereoFrame> readSourceFrame(SourceRegion region,
                                               double relativeFrame) const noexcept HBA_NONBLOCKING;
    std::optional<StereoFrame> rawFrame(std::int64_t frame) const noexcept HBA_NONBLOCKING {
        return history.read ({ history.retainedRegion().epoch, frame, 1 }, 0);
    }
    bool hasSourceError() const noexcept HBA_NONBLOCKING { return sourceError; }
    // Activation only: use the physical gate, not classic live-read availability.
    int currentSoundingFrames() const noexcept HBA_NONBLOCKING;
    void markCurrentTransformDecided() noexcept HBA_NONBLOCKING;
    // Only at the first sample of an undecided cut. The complete fixed source
    // must cover its entire planned physical gate and fit the classic extent.
    // Success freezes source/direction/rate AND the original output-frame budget.
    bool setCurrentTransform(SourceRegion completeFixedSpan, bool reverse) noexcept HBA_NONBLOCKING;
    bool sourceAvailable(SourceRegion completeFixedSpan) const noexcept HBA_NONBLOCKING;
    SourceRegion retainedSource() const noexcept HBA_NONBLOCKING;
    void advanceToUnits(double logicalUnits) noexcept HBA_NONBLOCKING;
    void retimeMusicalCut(int samplesToEnd, int samplesToGate,
                          std::int64_t renderedExclusiveEnd) noexcept HBA_NONBLOCKING;

    // Keeps the cut due to start on the next frame from starting there when its place lies at or past `unitsIntoBlock`
    // (the host's loop end, which it wraps at before that place comes): the cut before plays one frame more. With
    // `readOn` it reads on if it sounds to its end unfaded and untransformed (Rush's and Loops' joins); otherwise that
    // frame is silent, as its fade or gate left it. Returns whether it held one.
    bool holdCutStart(double unitsIntoBlock, bool readOn = true) noexcept HBA_NONBLOCKING;

    // Records one input frame and replaces it with the output frame.
    void process(float& left, float& right) noexcept HBA_NONBLOCKING;

    // Re-times the rest of the block for a new tempo: what has already played
    // stays, and everything after it is laid out again at the new length of a unit.
    void setSamplesPerUnit(double samplesPerUnit) noexcept HBA_NONBLOCKING;
    // The same, from where the host says the next frame is: `unitsIntoBlock` units past the block's place. A host whose
    // tempo moved within its last buffer (a ramp) has moved the song further than that buffer's tempo says; the rest
    // of the block is laid out again from the host's place, each cut on the frame nearest its own. Nothing changes
    // while the host agrees with the count to a thousandth of a frame, so a steady tempo plays the same in any buffers.
    void retime(double samplesPerUnit, double unitsIntoBlock) noexcept HBA_NONBLOCKING;
    // For this block only: count the current cut's elapsed units across re-times,
    // each stretch at the tempo it played at, rather than all of it at the last
    // tempo, so its cuts end on their grid points through tempo automation.
    void setExactRetime(bool exact) noexcept HBA_NONBLOCKING { exactRetime = exact; }
    // Counts the re-times that laid the rest of a block out again, so a motion drawn over a cut's frames (Tape's) can
    // follow each one, whether a tempo change or the host's place moved it.
    std::uint32_t layoutCount() const noexcept HBA_NONBLOCKING { return layouts; }

    std::span<const PlayingCut> cuts() const noexcept HBA_NONBLOCKING { return {playing.data(), playingCount}; }

    // The playing cut from its next frame on, as plain data, so a restart can let it
    // play on under what follows. It carries the cut's read and stereo matrix, not its
    // fade; the pad's Rush, which takes it, plays its cuts unfaded.
    struct Tail
    {
        SourceRegion source {};
        double position = 0.0, rate = 1.0;
        float ll = 1, lr = 0, rl = 0, rr = 1;
        std::uint64_t stretched = 0; // the stretched cut it goes on playing, by its serial
        // Renders the next frame; false once its source is gone.
        bool next(LivePlayer&, float& left, float& right) noexcept HBA_NONBLOCKING;
    };
    // Empty once the block has run out, its cut has gone silent, or under a transform.
    std::optional<Tail> tail() const noexcept HBA_NONBLOCKING;
    // Cut `index` of this block from its frame `position` on, which may be its end:
    // a cut that played to its end runs on as it would have. Empty if it fell
    // silent before `position`.
    std::optional<Tail> tail(std::size_t index, int position) const noexcept HBA_NONBLOCKING;

    // Index of the cut playing next; cuts().size() once the block has run out.
    std::size_t currentCut() const noexcept HBA_NONBLOCKING { return current; }

  private:
    int playableFor(const PlayingCut& cut, int soundingLength) const noexcept HBA_NONBLOCKING;
    void skipFinishedCuts() noexcept HBA_NONBLOCKING;
    void relayout(double newSamplesPerUnit, std::optional<double> unitsIntoBlock) noexcept HBA_NONBLOCKING;
    std::uint64_t serialOf(std::size_t index) const noexcept HBA_NONBLOCKING {
        return blocks * maxCutsPerBlock + index;
    }
    StretchVoice* voicePlaying(std::uint64_t serial) noexcept HBA_NONBLOCKING;
    std::optional<StereoFrame> readStretched() noexcept HBA_NONBLOCKING;
    std::int64_t recordedEnd() const noexcept HBA_NONBLOCKING;

    struct Transform
    {
        SourceRegion source;
        double rate;
        int outputFrames;
        bool reverse;
    };
    std::optional<Transform> transform;

    AudioHistory history;
    SourceRegion source {};
    // The cut playing and the one fading out under it.
    std::unique_ptr<std::array<StretchVoice, 2>> voices = std::make_unique<std::array<StretchVoice, 2>>();
    std::array<std::uint64_t, 2> voiceCut{};
    std::size_t lastVoice = 0;
    std::uint64_t blocks = 0; // started so far: from 1, so no cut's serial is 0
    std::optional<std::int64_t> rendering;
    bool sourceError = false;
    std::array<PlayingCut, maxCutsPerBlock> playing{};
    std::size_t playingCount = 0;
    int capacity = 0;
    std::size_t current = 0;
    int position = 0; // samples into the current cut
    bool exactRetime = false;
    std::uint32_t layouts = 0;
    // When exact: the current cut's units up to its last re-time (from its place in the block, so the fraction of a
    // frame its start was rounded by counts too).
    double retimedUnits = 0.0;
    int retimedPosition = 0;
    int declickSamples = 0;
    int attackSamples = 0;
    int releaseSamples = 0;
    lc::SliceCurve envelopeCurve = lc::SliceCurve::smooth;
    bool crossfadeBoundaries = false;
    double samplesPerUnit = 1.0;
};

} // namespace livecut::engine
