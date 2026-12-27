// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SpectralKernel.h"
#include <lc/slice_cursor.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace livecut::spectral
{
enum class Execution
{
    realtime,
    offline
};
enum class Availability
{
    disabled,
    waiting,
    priming,
    ready
};
enum class Fault { none, packetContract, staleResult, kernelFailure, callbackContract, stopped };
enum class EventKind { discontinuity, loopedBack, phraseCompleted, barStarted, phraseStarted };
struct Event
{
    EventKind kind = EventKind::discontinuity;
    bool fullStart = false;
    std::int64_t bar = 0;
    double phraseQuarterNotes = 0;
    double shiftBeats = 0; // loopedBack
    double bpm = 120.0;
    double beatsPerBar = 4.0;
    std::uint8_t procedure = 0;
    std::uint16_t seed = 1;
};
template <std::size_t Capacity> struct Events
{
    std::array<Event, Capacity> items{};
    std::size_t count = 0;
    // Overflow is retained for Stage validation; never drop/collapse an event.
    bool append (Event e) noexcept
    {
        if (count >= Capacity)
        {
            count = Capacity + 1;
            return false;
        }
        items[count++] = e;
        return true;
    }
};
struct Controls
{
    bool freeze = false;
    double smearMs = 0; // 0..2000, hop-rate magnitude EMA time constant
    float localMix = 1; // linear pre-spectral processed <-> spectral
};
struct OutputContext
{
    double quarterNotesPerSample = 0;
    float globalMix = 1, trimDb = 0, subAnchorHz = 0;
    bool running = false, bypass = false, hold = false, resetHold = false, limiter = false;
};
// Values captured from the original rendered sample, never a Cutter/timeline pointer.
struct DisplaySnapshot
{
    std::uint64_t transformEligible = 0, attackApplied = 0, reverseApplied = 0, transformIneligible = 0;
    // position: units into the phrase (before swing) at the sample's exclusive end; beat: the host's quarter notes
    // there; phrase: the Cutter's count of phrases (Cutter::phraseNumber()) it belongs to.
    double blockStart = 0, blockEnd = 0, position = 0, beat = 0, fractureTapeSpeed = 0;
    std::uint32_t phrase = 0;
    int phraseBars = 0, unitsPerBar = 8, transformReason = 0, cutterError = 0;
    int fractureFamily = 0, fractureState = 0, fractureVoices = 0;
    int resonatorState = 0, effectRoute = 0;
    bool cutting = false, timingSupported = true;
};
// All values own their storage. Seal only after the optional Cutter::endRenderContext.
// `before` holds its events in the order they were observed, NOT reconstructed from event kinds.
struct Packet
{
    std::int64_t sourceFrame = 0;
    std::uint64_t epoch = 1;
    Frame processed, raw;
    Controls spectral;
    OutputContext output;
    DisplaySnapshot display;
    lc::SliceCursor slice{};
    Events<4> before;
    Events<1> after; // exclusive sourceFrame+1, even with no next source sample
};
struct Result
{
    Packet packet;
    Frame spectralWet;
    Availability availability = Availability::waiting;
    Fault fault = Fault::none;
    bool valid = false, recoveryRequired = false;
    Frame localWet () const noexcept;
    bool holdEligible () const noexcept;
    bool captureHasWarmup () const noexcept;
};
struct TestHooks
{
    std::atomic<bool> corruptOutput{false}; // the next result that will be heard is mistagged: stale, so it gates
};
struct Preparation
{
    double sampleRate = 48000;
    bool enabled = true;
    TestHooks* testHooks = nullptr; // test seam, outliving the Stage
};
class StopHandle
{
  public:
    StopHandle () = default;
    void requestStop() const noexcept; // lifecycle/off audio: the Stage gates from its next frame
    bool requested () const noexcept;

  private:
    struct State;
    std::shared_ptr<State> state;
    explicit StopHandle (std::shared_ptr<State>);
    friend class Stage;
};
class Stage
{
  public:
    explicit Stage (Preparation);
    ~Stage(); // off audio, after callback exclusion
    Stage (const Stage &) = delete;
    Stage &operator= (const Stage &) = delete;
    // The audio thread runs the kernel itself and never waits, in either mode, so a realtime callback renders what
    // an offline one does, sample for sample, at any block size or render speed.
    void beginCallback (Execution) noexcept;
    Result process (const Packet &) noexcept;
    void endCallback() noexcept;
    void requestStop() noexcept;    // lifecycle/off audio: safe cancellation; does not destroy
    StopHandle stopHandle () const; // copy off audio before publishing the prepared stream
    Fault fault () const noexcept;
    int latency() const noexcept; // Ds, the spectral delay in samples; the Cutter's look-ahead L0 is separate
    int guardFrames () const noexcept;
    const Configuration &configuration () const noexcept;
    // Kernel slices done at once because a result fell due before the pace reached it (audio thread only).
    std::uint64_t urgentSlices() const noexcept;
    std::size_t explicitStorageBytes () const noexcept; // immutable capacities
  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
static_assert (std::is_trivially_copyable_v<Packet>);
} // namespace livecut::spectral
