// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "engine/DelayTimeline.h"
#include "engine/EngineSettings.h"
#include "engine/ExactEquality.h"
#include "engine/OnsetDetector.h"
#include "engine/PadKeys.h"
#include "engine/PhrasePads.h"
#include "engine/ValueTimeline.h"
#include "spectral/SpectralStage.h"
#include <hba/dsp/transport_run.h>
#include <lc/modulation.h>
#include <lc/modulators.h>
#include <lc/params.h>
#include <limits>
#include <stdexcept>

namespace livecut
{
using ProcessingMode = engine::ProcessingMode;

// What a callback plays with, besides its transport: every parameter as the host has it, the performer's MIDI
// sources (wheel and pressure 0..1, slide -1..1) and whether a MIDI note or the editor's Cut button holds Cut.
struct RenderInputs {
    lc::Params params = lc::Params::defaults();
    float wheel = 0.0f, pressure = 0.0f, slide = 0.0f;
    bool cutHeld = false;
    LIVECUT_EXACT_EQUALITY(RenderInputs)
};
// What changes every callback: the host's transport and one-shot requests.
struct CallbackTransport {
    engine::Timing timing;
    engine::Position position;
    double ppq = 0.0;
    double beatsToLoopEnd =
        std::numeric_limits<double>::infinity(); // HostSync's; infinite while the host isn't looping
    // How far the place lies, in beats, from where the last callback's tempo led, though the host plays on. Where it
    // went back round its loop (`looped`), its place in the bar: that moves only if the loop isn't whole bars long.
    float step = 0.0f;
    bool running = false, bypass = false, resetHold = false, looped = false;
};

// The modulation matrix and the drawn curves a callback plays with: carried through Studio's delay with the
// parameters they were set beside, so a preset load or an undo lands whole.
struct RenderPatch {
    lc::ModRoutes routes{};
    lc::ModCurves curves{};
    bool operator==(const RenderPatch&) const = default;
};

// One callback's original context. Studio renders it half a second later, so
// the transport is kept per callback and the inputs only when they change.
struct RenderContext : CallbackTransport {
    RenderInputs inputs;
};

// One physical stream, exclusively mutated by audio after preparation/swap.
// The processor keeps Hold, mixer and CaptureService stable across mode changes.
struct StreamResources : private engine::Cutter::SourceContext
{
    using Timeline = engine::DelayTimeline<CallbackTransport>;
    // Settings changes at least this many frames apart render exactly; a sooner
    // change lands early by less than this, merged into the previous one.
    static constexpr int exactSettingsFrames = 32;
    // The same for the routes and curves, which a hand changes far less often and which weigh more.
    static constexpr int exactPatchFrames = 1024;
    StreamResources (double rate, ProcessingMode selected, bool spectralRequested = false, spectral::TestHooks* hooks = nullptr)
        : sampleRate (rate), mode (selected), spectralEnabled (spectralRequested)
    {
        if (!std::isfinite (rate) || rate < 8000.0 || rate > 384000.0)
            throw std::invalid_argument ("Unsupported processing rate");
        baseLatency = mode == ProcessingMode::studio ? static_cast<int> (std::lround (.5 * rate)) : 0;
        if (spectralEnabled)
        {
            spectral = std::make_unique<spectral::Stage> (spectral::Preparation{rate, true, hooks});
            stopPublication = std::make_shared<const spectral::StopHandle> (spectral->stopHandle ());
        }
        latency = baseLatency + (spectral ? spectral->latency () : 0);
        cutter.prepare (rate, baseLatency);
        pads.prepare(rate);
        keyDelay.resize(static_cast<std::size_t>(baseLatency) + 1u);
        if (!detector.prepare(rate, 8192, 3.0) || !timeline.prepare(baseLatency) ||
            !settingsTimeline.prepare(baseLatency, exactSettingsFrames) ||
            !patchTimeline.prepare(baseLatency, exactPatchFrames))
            throw std::runtime_error ("Cannot prepare stream metadata");
        cutter.setTransformSource (detector, *this);
    }

    // The patch in effect from the callback appendContext records next (call it first).
    bool recordPatch(const RenderPatch& patch) noexcept HBA_NONBLOCKING {
        return patchTimeline.record(inputFrame, patch);
    }

    // The context comes at the host's own place, and renders from Input Offset behind it.
    bool appendContext (RenderContext context, int frames, std::uint64_t &epochCounter)
    {
        if (frames == 0)
            return true;
        auto discontinuous = !haveInput || context.running != lastRunning;
        if (context.running) {
            // Judged where the host is: the offset is a time, worth more or fewer beats at every tempo.
            const auto beatsPerFrame = context.timing.bpm / 60.0 / sampleRate;
            const auto offset = context.inputs.params.whole(lc::ParamId::syncSamples);
            const bool goesOn = !discontinuous;
            discontinuous |= run.moved(context.ppq - expectedPpq, context.timing.bpm, frames / sampleRate);
            const auto beatsPerBar = context.timing.beatsPerBar, beats = context.position.beatsIntoBar;
            context.looped = goesOn && discontinuous && context.ppq < expectedPpq &&
                             expectedPpq >= loopEnd - kLoopEndSlack && beatsPerBar == lastBeatsPerBar;
            const auto shift = std::remainder(beats - expectedBeats, beatsPerBar);
            loopEnd = context.ppq + context.beatsToLoopEnd;
            expectedBeats = beats + frames * beatsPerFrame;
            lastBeatsPerBar = beatsPerBar;
            discontinuous |= std::abs(offset - lastOffset) * beatsPerFrame > .001;
            expectedPpq = context.ppq + frames * beatsPerFrame;
            lastOffset = offset;
            if (offset != 0)
                applyInputOffset(context, offset * context.timing.bpm / (60.0 * sampleRate));
            context.step = static_cast<float>(context.looped  ? shift
                                              : discontinuous ? 0.0
                                                              : context.ppq - expectedPlace);
            expectedPlace = context.ppq + frames * beatsPerFrame;
        }
        if (discontinuous)
        {
            if (epochCounter == std::numeric_limits<std::uint64_t>::max ())
                return false;
            inputEpoch = ++epochCounter;
            epochStart = inputFrame;
            if (!detector.beginTransportEpoch (inputEpoch))
                return false;
        }
        if (!timeline.append(inputFrame, frames, inputEpoch, epochStart, context) ||
            !settingsTimeline.record(inputFrame, context.inputs))
            return false;
        haveInput = true;
        lastRunning = context.running;
        return true;
    }

    // Looks up the original context of the callback starting or continuing at
    // frame; rendering holds a copy until the owner resets it.
    bool beginRendering(std::int64_t frame) noexcept HBA_NONBLOCKING {
        const auto lookup = timeline.lookup(frame);
        const auto settings = settingsTimeline.valueAt(frame);
        const auto patch = patchTimeline.valueAt(frame);
        if (!lookup || !settings || !patch) {
            rendering.reset();
            return false;
        }
        rendering = Rendering{{lookup->segment.context, *settings},
                              *patch,
                              lookup->offset,
                              lookup->segment.frameCount,
                              lookup->segment.transportEpoch};
        return true;
    }

    // cursor is the next frame to render.
    bool retireBefore(std::int64_t cursor) noexcept HBA_NONBLOCKING {
        if (!timeline.retireBefore(cursor))
            return false;
        settingsTimeline.retireBefore(cursor);
        patchTimeline.retireBefore(cursor);
        return true;
    }

    std::optional<engine::Cutter::TransportBounds>
    sourceBoundsAt(std::int64_t frame) const noexcept HBA_NONBLOCKING override {
        if (const auto epoch = timeline.sourceEpoch (frame))
            return engine::Cutter::TransportBounds{epoch->id, epoch->start, epoch->end};
        return std::nullopt;
    }

    // A held key must never be coalesced with a neighbouring settings change, even in Studio.
    std::vector<engine::PadInput> keyDelay;
    std::int64_t lastPanic = -1;
    engine::PhrasePads pads;
    engine::Cutter cutter;
    engine::OnsetDetector detector;
    struct Rendering {
        RenderContext context;
        RenderPatch patch;
        std::int64_t offset, frameCount;
        std::uint64_t transportEpoch;
    };
    Timeline timeline;
    engine::ValueTimeline<RenderInputs> settingsTimeline;
    engine::ValueTimeline<RenderPatch> patchTimeline;
    std::optional<Rendering> rendering;
    double sampleRate;
    ProcessingMode mode;
    bool spectralEnabled = false;
    std::unique_ptr<spectral::Stage> spectral;
    std::shared_ptr<const spectral::StopHandle> stopPublication;
    int latency = 0, baseLatency = 0;
    std::int64_t inputFrame = 0, nextRender = 0, epochStart = 0;
    hba::dsp::TransportRun run;
    double expectedPpq = 0.0, expectedPlace = 0.0; // where the last callback's tempo leads the host, and the rendering
    int lastOffset = 0;                            // Input Offset, in samples
    // The last callback's: where the host's loop ends, and its place in the bar and meter as it ended.
    double loopEnd = std::numeric_limits<double>::infinity(), expectedBeats = 0.0, lastBeatsPerBar = 0.0;
    // A tempo that moves inside a callback turns the host a little before or after where it was led to.
    static constexpr double kLoopEndSlack = 0.125;
    std::uint64_t inputEpoch = 0, renderEpoch = 0, spectralEpoch = 0;
    bool haveInput = false, lastRunning = false, fault = false;
    std::int64_t silentBefore = 0; // what came in before this frame is not heard

  private:
    static void applyInputOffset(CallbackTransport& context, double beats) noexcept HBA_NONBLOCKING {
        context.ppq -= beats;
        const auto local = context.position.beatsIntoBar - beats;
        const auto bars = std::floor(local / context.timing.beatsPerBar);
        context.position.bar += static_cast<std::int64_t>(bars);
        context.position.beatsIntoBar = local - bars * context.timing.beatsPerBar;
        context.beatsToLoopEnd += beats;
    }
};
} // namespace livecut
