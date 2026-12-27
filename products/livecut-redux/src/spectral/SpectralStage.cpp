// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpectralStage.h"
#include <cmath>
#include <limits>
#include <vector>

namespace livecut::spectral
{
namespace
{
Availability availability(SpectralState s) noexcept HBA_NONBLOCKING {
    switch (s)
    {
    case SpectralState::waiting:
        return Availability::waiting;
    case SpectralState::priming:
        return Availability::priming;
    case SpectralState::ready:
        return Availability::ready;
    }
    return Availability::waiting;
}
bool finiteRange (double v, double low, double high) noexcept
{
    return std::isfinite (v) && v >= low && v <= high;
}
bool validPacket (const Packet &p) noexcept
{
    if (p.before.count > p.before.items.size () || p.after.count > p.after.items.size () || p.epoch == 0 ||
        !finiteRange (p.spectral.smearMs, 0, 2000) || !finiteRange (p.spectral.localMix, 0, 1) || !finiteRange (p.output.globalMix, 0, 1) ||
        !std::isfinite (p.output.trimDb) || !finiteRange (p.output.quarterNotesPerSample, 0, 1))
        return false;
    for (std::size_t i = 0; i < p.before.count; ++i)
    {
        const auto &e = p.before.items[i];
        switch (e.kind)
        {
        case EventKind::discontinuity:
        case EventKind::phraseCompleted:
        case EventKind::barStarted:
            break;
        case EventKind::loopedBack:
            if (!std::isfinite(e.shiftBeats))
                return false;
            break;
        case EventKind::phraseStarted:
            if (!std::isfinite (e.phraseQuarterNotes) || e.phraseQuarterNotes <= 0)
                return false;
            break;
        default:
            return false;
        }
    }
    // endRenderContext emits completion only, at exclusive sourceFrame+1.
    return p.after.count == 0 || p.after.items[0].kind == EventKind::phraseCompleted;
}
} // namespace
struct StopHandle::State
{
    std::atomic<bool> stopping{false};
};
StopHandle::StopHandle (std::shared_ptr<State> s) : state (std::move (s)) {}
void StopHandle::requestStop () const noexcept
{
    if (state)
        state->stopping.store(true, std::memory_order_release);
}
bool StopHandle::requested () const noexcept
{
    return state && state->stopping.load (std::memory_order_acquire);
}
// The audio thread runs the kernel itself, so a result is never missing when due, whatever the host's block sizes
// or render speed: a realtime callback renders what an offline one does, sample for sample. The kernel takes each
// frame as soon as it is free; the work of a window (two FFTs a channel and the bins between) is sliced and paced
// to twice its average rate, so it spreads over the hop rather than landing in one callback. Whatever the pace
// leaves undone when a result falls due (the guard's end) is done then.
struct Stage::Impl
{
    // One frame: its input until the kernel takes it, then its wet result until it is due.
    struct Slot {
        Frame processed;
        std::uint64_t epoch = 1;
        Wola::Controls controls;
        Frame wet;
        std::int64_t source = -1;
        std::uint64_t outputEpoch = 0;
        Availability state = Availability::waiting;
    };
    explicit Impl(Preparation p)
        : prepared(p), config(Configuration::prepare(p.sampleRate, 4096)), guard(config.size),
          kernel(p.enabled ? std::make_unique<Wola>(p.sampleRate, 4096) : nullptr),
          // A frame's slot is live from its packet until its result is read, guard frames later.
          slots(p.enabled ? static_cast<std::size_t>(guard) + 1 : 0),
          metadata(p.enabled ? static_cast<std::size_t>(config.size + guard) : 0),
          kernelEpochs(p.enabled ? static_cast<std::size_t>(config.size) : 0),
          pace(kernel ? 2 * kernel->slicesPerWindow() : 0) {}
    Fault fault () const noexcept
    {
        const auto f = failure.load (std::memory_order_acquire);
        return f == Fault::none && cancellation.state->stopping.load (std::memory_order_acquire) ? Fault::stopped : f;
    }
    bool healthy () const noexcept
    {
        return fault () == Fault::none;
    }
    void fail (Fault f) noexcept
    {
        auto none = Fault::none;
        failure.compare_exchange_strong(none, f, std::memory_order_acq_rel);
    }
    Result gated() const noexcept {
        Result r;
        r.fault = fault();
        r.recoveryRequired = r.fault != Fault::none;
        return r;
    }
    Slot& slot(std::int64_t frame) noexcept {
        return slots[static_cast<std::size_t>(frame % static_cast<std::int64_t>(slots.size()))];
    }
    // The kernel takes the frame at the cursor. A new epoch first queues the old one's closing windows and its own
    // reset, and the frame waits for them. False on a kernel failure.
    bool feed() noexcept HBA_NONBLOCKING {
        auto& frame = slot(cursor);
        // Close the admitted old suffix under its own controls. A request on the first new-epoch frame applies
        // only after that closure.
        if (frame.epoch != epoch) {
            if (!kernel->startEpoch(frame.epoch))
                return false; // unordered epochs
            epoch = frame.epoch;
            return true;
        }
        if (frame.controls.freeze != active.freeze || frame.controls.smearMs < active.smearMs ||
            frame.controls.smearMs > active.smearMs) {
            if (!kernel->setControls(frame.controls))
                return false;
            active = frame.controls;
        }
        const auto kernelSlot = static_cast<std::size_t>(cursor % config.size);
        const auto outputEpoch = kernelEpochs[kernelSlot];
        kernelEpochs[kernelSlot] = epoch;
        frame.wet = kernel->advance(frame.processed);
        frame.source = cursor - config.size;
        frame.outputEpoch = outputEpoch;
        if (frame.source >= 0 && prepared.testHooks && prepared.testHooks->corruptOutput.exchange(false))
            ++frame.source;
        const auto& diagnostics = kernel->diagnostics();
        frame.state = availability(diagnostics.outputState);
        ++cursor;
        // The overlap-add's owner must be the delayed source's epoch, and the output finite.
        return (diagnostics.outputEpoch == 0 || diagnostics.outputEpoch == outputEpoch) &&
               std::isfinite(frame.wet.left) && std::isfinite(frame.wet.right);
    }
    // The kernel's work for this packet: every frame up to `newest` in as soon as the kernel is free, and slices
    // paced by credit, unless the result for `due` isn't done yet. False on a kernel failure.
    bool work(std::int64_t newest, std::int64_t due) noexcept HBA_NONBLOCKING {
        credit += pace;
        for (;;) {
            if (kernel->idle()) {
                if (cursor > newest) {
                    credit = 0; // no saving up while idle
                    return true;
                }
                if (!feed())
                    return false;
                continue;
            }
            if (cursor > due) {
                if (credit < config.hop)
                    return true;
                credit -= config.hop;
            } else
                ++urgent;
            kernel->slice();
        }
    }
    Result processPacket(const Packet& p) noexcept HBA_NONBLOCKING {
        const auto latency = prepared.enabled ? config.size + guard : 0;
        if (!callbackOpen) {
            fail(Fault::callbackContract);
            return gated();
        }
        if (!healthy())
            return gated();
        if (!validPacket(p) || p.sourceFrame != nextFrame || p.epoch < lastEpoch ||
            nextFrame >= std::numeric_limits<std::int64_t>::max() - latency) {
            fail(Fault::packetContract);
            return gated();
        }
        lastEpoch = p.epoch;
        if (!prepared.enabled) {
            ++nextFrame;
            Result r;
            r.packet = p;
            r.spectralWet = p.processed;
            r.availability = Availability::disabled;
            r.valid = true;
            return r;
        }
        auto& input = slot(nextFrame);
        input.processed = p.processed;
        input.epoch = p.epoch;
        input.controls = {p.spectral.freeze, p.spectral.smearMs};
        const auto due = nextFrame - guard; // the frame whose result is read now; negative: none yet
        if (!work(nextFrame, due)) {
            fail(Fault::kernelFailure);
            return gated();
        }
        const auto metadataSlot = static_cast<std::size_t>(nextFrame % latency);
        Result result;
        if (nextFrame >= latency) {
            result.packet = metadata[metadataSlot];
            result.valid = true;
        }
        metadata[metadataSlot] = p;
        if (result.valid) {
            const auto& wet = slot(due);
            if (wet.source != result.packet.sourceFrame || wet.outputEpoch != result.packet.epoch ||
                result.packet.sourceFrame != nextFrame - latency) {
                fail(Fault::staleResult);
                return gated();
            }
            result.spectralWet = wet.wet;
            result.availability = wet.state;
        }
        ++nextFrame;
        return healthy() ? result : gated();
    }
    Preparation prepared;
    Configuration config;
    int guard;
    std::unique_ptr<Wola> kernel;
    std::vector<Slot> slots;                 // fixed guard + 1 frames
    std::vector<Packet> metadata;            // fixed Ds slots
    std::vector<std::uint64_t> kernelEpochs; // the epoch of each of the kernel's last N frames
    Wola::Controls active;                   // the kernel's
    std::uint64_t epoch = 1;                 // the kernel's
    std::int64_t cursor = 0;                 // the next frame the kernel takes
    std::int64_t pace, credit = 0;           // slices a frame earns, in hop units, and the credit unspent
    std::uint64_t urgent = 0;                // slices done unpaced because a result was due
    std::atomic<Fault> failure{Fault::none};
    StopHandle cancellation{std::make_shared<StopHandle::State>()};
    std::int64_t nextFrame = 0;
    std::uint64_t lastEpoch = 0;
    bool callbackOpen = false;
};
static_assert (std::atomic<bool>::is_always_lock_free);
static_assert (std::atomic<Fault>::is_always_lock_free);
Stage::Stage (Preparation p) : impl (std::make_unique<Impl> (p)) {}
Stage::~Stage () = default;
void Stage::requestStop() noexcept { impl->cancellation.requestStop(); }
StopHandle Stage::stopHandle () const
{
    return impl->cancellation;
}
Fault Stage::fault () const noexcept
{
    return impl->fault ();
}
int Stage::latency () const noexcept
{
    return impl->prepared.enabled ? impl->config.size + impl->guard : 0;
}
int Stage::guardFrames () const noexcept
{
    return impl->prepared.enabled ? impl->guard : 0;
}
const Configuration &Stage::configuration () const noexcept
{
    return impl->config;
}
std::uint64_t Stage::urgentSlices() const noexcept { return impl->urgent; }
void Stage::beginCallback (Execution e) noexcept
{
    auto &state = *impl;
    if (state.callbackOpen || (e != Execution::realtime && e != Execution::offline))
    {
        state.fail (Fault::callbackContract);
        return;
    }
    state.callbackOpen = true;
}
Result Stage::process(const Packet& p) noexcept { return impl->processPacket(p); }
void Stage::endCallback () noexcept
{
    auto &state = *impl;
    if (!state.callbackOpen)
    {
        state.fail (Fault::callbackContract);
        return;
    }
    state.callbackOpen = false;
}
std::size_t Stage::explicitStorageBytes () const noexcept
{
    const auto &s = *impl;
    return sizeof(*this) + sizeof(Impl) + sizeof(StopHandle::State) + s.slots.capacity() * sizeof(Impl::Slot) +
           s.metadata.capacity() * sizeof(Packet) + s.kernelEpochs.capacity() * sizeof(std::uint64_t) +
           (s.kernel ? s.kernel->explicitStorageBytes() : 0);
}
Frame Result::localWet () const noexcept
{
    if (!valid)
        return {};
    const auto mix = packet.spectral.localMix;
    // localMix is validated to 0..1 on admission.
    if (availability == Availability::disabled || mix <= 0.0f)
        return packet.processed;
    if (mix >= 1.0f)
        return spectralWet;
    return {packet.processed.left + mix * (spectralWet.left - packet.processed.left),
            packet.processed.right + mix * (spectralWet.right - packet.processed.right)};
}
bool Result::holdEligible () const noexcept
{
    return valid && (availability == Availability::disabled || packet.spectral.localMix <= 0.0f ||
                     availability == Availability::ready);
}
bool Result::captureHasWarmup () const noexcept
{
    return valid && packet.output.running && !packet.output.bypass && packet.spectral.localMix > 0 &&
           (availability == Availability::waiting || availability == Availability::priming);
}
} // namespace livecut::spectral
