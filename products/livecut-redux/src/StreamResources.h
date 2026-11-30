// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "Parameters.h"
#include "engine/DelayTimeline.h"
#include "engine/OnsetDetector.h"
#include "engine/ValueTimeline.h"
#include "spectral/SpectralStage.h"
#include <limits>
#include <stdexcept>

namespace livecut
{
// What changes every callback: the host's transport and one-shot requests.
struct CallbackTransport {
    engine::Timing timing;
    engine::Position position;
    double ppq = 0.0;
    bool running = false, bypass = false, resetHold = false;
};

// One callback's original context. Studio renders it half a second later, so
// the transport is kept per callback and the settings only when they change.
struct RenderContext : CallbackTransport {
    Settings settings;
};

// One physical stream, exclusively mutated by audio after preparation/swap.
// The processor keeps Hold, mixer and CaptureService stable across mode changes.
struct StreamResources : private engine::Cutter::SourceContext
{
    using Timeline = engine::DelayTimeline<CallbackTransport>;
    // Settings changes at least this many frames apart render exactly; a sooner
    // change lands early by less than this, merged into the previous one.
    static constexpr int exactSettingsFrames = 32;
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
        if (!detector.prepare(rate, 8192, 3.0) || !timeline.prepare(baseLatency) ||
            !settingsTimeline.prepare(baseLatency, exactSettingsFrames))
            throw std::runtime_error ("Cannot prepare stream metadata");
        cutter.setTransformSource (detector, *this);
    }

    bool appendContext (RenderContext context, int frames, std::uint64_t &epochCounter)
    {
        if (frames == 0)
            return true;
        auto discontinuous = !haveInput || context.running != lastRunning;
        if (haveInput && context.running && lastRunning)
            discontinuous |= std::abs (context.ppq - expectedPpq) > .001;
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
            !settingsTimeline.record(inputFrame, context.settings))
            return false;
        haveInput = true;
        lastRunning = context.running;
        if (context.running)
            expectedPpq = context.ppq + frames * context.timing.bpm / 60.0 / sampleRate;
        return true;
    }

    // Looks up the original context of the callback starting or continuing at
    // frame; rendering holds a copy until the owner resets it.
    bool beginRendering(std::int64_t frame) noexcept HBA_NONBLOCKING {
        const auto lookup = timeline.lookup(frame);
        const auto settings = settingsTimeline.valueAt(frame);
        if (!lookup || !settings) {
            rendering.reset();
            return false;
        }
        rendering = Rendering{{lookup->segment.context, *settings},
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
        return true;
    }

    std::optional<engine::Cutter::TransportBounds>
    sourceBoundsAt(std::int64_t frame) const noexcept HBA_NONBLOCKING override {
        if (const auto epoch = timeline.sourceEpoch (frame))
            return engine::Cutter::TransportBounds{epoch->id, epoch->start, epoch->end};
        return std::nullopt;
    }

    engine::Cutter cutter;
    engine::OnsetDetector detector;
    struct Rendering {
        RenderContext context;
        std::int64_t offset, frameCount;
        std::uint64_t transportEpoch;
    };
    Timeline timeline;
    engine::ValueTimeline<Settings> settingsTimeline;
    std::optional<Rendering> rendering;
    double sampleRate;
    ProcessingMode mode;
    bool spectralEnabled = false;
    std::unique_ptr<spectral::Stage> spectral;
    std::shared_ptr<const spectral::StopHandle> stopPublication;
    int latency = 0, baseLatency = 0;
    std::int64_t inputFrame = 0, nextRender = 0, epochStart = 0;
    double expectedPpq = 0.0;
    std::uint64_t inputEpoch = 0, renderEpoch = 0;
    bool haveInput = false, lastRunning = false, fault = false;
};
} // namespace livecut
