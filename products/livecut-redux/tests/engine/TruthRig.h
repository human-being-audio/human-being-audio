// SPDX-License-Identifier: GPL-3.0-or-later
// A host for truth tests: drives the Cutter with a drum loop through the render-context API the processor uses
// (beginRenderContext, ingestInputFrame, renderOne, endRenderContext), with the modulation runtime answering it,
// and keeps every phrase's report as last planned, with the forecast input taken as it started.
#pragma once

#include "DrumLoop.h"

#include "engine/Cutter.h"
#include "engine/EngineSettings.h"
#include "engine/EngineTelemetry.h"
#include "engine/Forecast.h"
#include "engine/ModulationRuntime.h"
#include "engine/OnsetDetector.h"

#include <lc/modulation.h>
#include <lc/modulators.h>
#include <lc/params.h>
#include <lc/telemetry.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace livecut::engine::testing {

inline constexpr double kTruthRate = 48000.0;

struct Patch {
    lc::Params params = lc::Params::defaults();
    lc::ModRoutes routes = lc::defaultRoutes();
    lc::ModCurves curves = lc::defaultModCurves();
};

// A phrase as the engine last planned it, and what forecastPhrase needs to draw it, taken as it played.
struct PlannedPhrase {
    lc::PhraseReport report{};
    ForecastInput input{};
};

class TruthRig {
  public:
    // `provider`: block-time modulation answers the Cutter (as the processor runs it); otherwise only the setters.
    TruthRig(const TruthRig&) = delete;
    TruthRig& operator=(const TruthRig&) = delete;
    explicit TruthRig(const Patch& patch, bool provider = true)
        : loop(55.0, DrumLoop::Bass::sine), withProvider(provider), settings(settingsFrom(patch.params)) {
        cutter = std::make_unique<Cutter>();
        cutter->prepare(kTruthRate);
        detector = std::make_unique<OnsetDetector>();
        detector->prepare(kTruthRate, std::size_t{1} << 16);
        cutter->setTransformSource(*detector, bounds);
        runtime = std::make_unique<ModulationRuntime>();
        runtime->prepare(kTruthRate);
        runtime->setParams(patch.params);
        runtime->setRoutes(patch.routes);
        runtime->setCurves(patch.curves);
        if (provider)
            cutter->setBlockSettingsSource(runtime.get());
        apply(*cutter, settings);
    }

    // The drum loop, stereo: its right channel a little later and quieter.
    float inputLeft(std::int64_t at) const {
        const auto n = static_cast<std::int64_t>(loop.samples.size());
        return loop.samples[static_cast<std::size_t>(at % n)];
    }
    float inputRight(std::int64_t at) const {
        const auto n = static_cast<std::int64_t>(loop.samples.size());
        return 0.8f * loop.samples[static_cast<std::size_t>((at + 777) % n)];
    }

    // One processing block of `count` frames from the host's position `ppq` at `bpm`.
    void block(double ppq, double bpm, int count, double beatsPerBar = 4.0) {
        const auto bar = static_cast<std::int64_t>(std::floor(ppq / beatsPerBar));
        const Position position{bar, ppq - static_cast<double>(bar) * beatsPerBar};
        const Timing timing{bpm, beatsPerBar};
        runtime->beginBlock({ppq, position, timing, frame}, *cutter);
        apply(*cutter, withProvider ? runtime->settings() : settings);
        cutter->beginRenderContext(timing, position, frame, 0, nullptr);
        for (int i = 0; i < count; ++i, ++frame) {
            const auto left = inputLeft(frame), right = inputRight(frame);
            detector->process(frame, left, right);
            cutter->ingestInputFrame(frame, {left, right});
            auto outLeft = left, outRight = right;
            cutter->renderOne(frame, outLeft, outRight, i, nullptr);
            hostPpq.push_back(ppq + static_cast<double>(i) * bpm / 60.0 / kTruthRate);
            outputLeft.push_back(outLeft);
            outputRight.push_back(outRight);
            snapshot();
        }
        cutter->endRenderContext(count, nullptr);
        // Read the cuts that started before the Cutter's log wraps.
        for (; drained < cutter->playedCutCount(); ++drained)
            if (const auto cut = cutter->playedCut(drained))
                started.push_back(*cut);
    }

    // `frames` frames from `ppq` at a steady `bpm`, in buffers of `buffer`.
    void play(double ppq, double bpm, std::int64_t frames, int buffer, double beatsPerBar = 4.0) {
        const auto beatsPerFrame = bpm / 60.0 / kTruthRate;
        for (std::int64_t done = 0; done < frames;) {
            const auto count = static_cast<int>(std::min<std::int64_t>(buffer, frames - done));
            block(ppq + static_cast<double>(done) * beatsPerFrame, bpm, count, beatsPerBar);
            done += count;
        }
    }

    // Every phrase that ended, and the one still playing.
    std::vector<PlannedPhrase> phrases() const {
        auto all = finished;
        if (current)
            all.push_back(*current);
        return all;
    }
    const std::vector<PlannedPhrase>& finishedPhrases() const { return finished; }

    // Every cut that started, oldest first (read after each processing block, before the Cutter's log wraps).
    const std::vector<Cutter::PlayedCut>& playedCuts() const { return started; }

    DrumLoop loop;
    std::unique_ptr<Cutter> cutter;
    std::unique_ptr<OnsetDetector> detector;
    std::unique_ptr<ModulationRuntime> runtime;
    std::int64_t frame = 0;
    std::vector<double> hostPpq; // each rendered frame's place on the host's timeline
    std::vector<float> outputLeft, outputRight;
    std::vector<Cutter::PlayedCut> started;
    std::uint64_t drained = 0;

  private:
    struct Bounds final : Cutter::SourceContext {
        std::optional<Cutter::TransportBounds> sourceBoundsAt(std::int64_t at) const noexcept HBA_NONBLOCKING override {
            if (at < 0)
                return std::nullopt;
            return Cutter::TransportBounds{1, 0, std::nullopt};
        }
    };

    void snapshot() {
        if (!cutter->isCutting() || cutter->reportSerial() == lastSerial)
            return;
        lastSerial = cutter->reportSerial();
        if (!current || cutter->phraseNumber() != currentNumber) {
            if (current)
                finished.push_back(*current);
            current = std::make_unique<PlannedPhrase>();
            currentNumber = cutter->phraseNumber();
        }
        cutter->reportPhrase(current->report);
        // Placed on the host's timeline by the runtime; without it, the bar line from the start of the timeline.
        const auto& origin = runtime->phrase();
        current->report.startPpq = runtime->hasPhrase() && origin.bar == current->report.bar
                                       ? origin.startPpq
                                       : static_cast<double>(current->report.bar) * current->report.beatsPerBar;
        // What the phrase took over can settle as its first block starts: read it while the phrase plays.
        current->input = runtime->forecastInput(current->report, cutter->phraseCarry());
    }

    bool withProvider;
    Settings settings;
    Bounds bounds;
    std::uint32_t lastSerial = 0;
    std::uint32_t currentNumber = 0;
    std::unique_ptr<PlannedPhrase> current;
    std::vector<PlannedPhrase> finished;
};

// The first difference between the engine's report of a phrase and a forecast of it ("" when they agree): every
// header field, block and cut, exactly, but for what only playing sets (the serial, which blocks are planned, and
// the started, reversed and aligned flags). `cutShort`: the engine's phrase was cut short (a jump, a restart), so
// its blocks are the forecast's first ones.
inline std::string reportDifference(const lc::PhraseReport& engine, const lc::PhraseReport& forecast,
                                    bool cutShort = false) {
    std::ostringstream out;
    out.precision(17);
    const auto field = [&out](const char* name, auto a, auto b) {
        if (a == b)
            return false;
        out << name << ": engine " << +a << ", forecast " << +b;
        return true;
    };
    if (field("bar", engine.bar, forecast.bar) || field("startPpq", engine.startPpq, forecast.startPpq) ||
        field("bars", engine.bars, forecast.bars) || field("unitsPerBar", engine.unitsPerBar, forecast.unitsPerBar) ||
        field("beatsPerBar", engine.beatsPerBar, forecast.beatsPerBar) ||
        field("startUnits", engine.startUnits, forecast.startUnits) ||
        field("procedure", engine.procedure, forecast.procedure) || field("reader", engine.reader, forecast.reader) ||
        (!cutShort && (field("overflow", engine.overflow, forecast.overflow) ||
                       field("blockCount", engine.blockCount, forecast.blockCount) ||
                       field("cutCount", engine.cutCount, forecast.cutCount))))
        return out.str();
    if (cutShort && (engine.blockCount > forecast.blockCount || engine.cutCount > forecast.cutCount))
        return "the engine planned more than the forecast";
    for (std::size_t b = 0; b < engine.blockCount; ++b) {
        const auto& x = engine.blocks[b];
        const auto& y = forecast.blocks[b];
        out << "block " << b << " ";
        if (field("start", x.start, y.start) || field("end", x.end, y.end) ||
            field("firstCut", x.firstCut, y.firstCut) || field("cutCount", x.cutCount, y.cutCount) ||
            field("kind", static_cast<int>(x.kind), static_cast<int>(y.kind)) || field("reader", x.reader, y.reader) ||
            field("planned", x.planned, std::uint8_t{1}) || field("forecast", y.planned, std::uint8_t{0}))
            return out.str();
        out.str("");
    }
    for (std::size_t c = 0; c < engine.cutCount; ++c) {
        const auto& x = engine.cuts[c];
        const auto& y = forecast.cuts[c];
        out << "cut " << c << " ";
        if (field("start", x.start, y.start) || field("units", x.units, y.units) || field("gate", x.gate, y.gate) ||
            field("source", x.source, y.source) || field("amp", x.amp, y.amp) || field("pan", x.pan, y.pan) ||
            field("cents", x.cents, y.cents) || field("rate", x.rate, y.rate) || field("block", x.block, y.block) ||
            field("repeat", x.repeat, y.repeat) || field("loopLevel", x.loopLevel, y.loopLevel) ||
            field("live", x.flags & lc::kCutLive, y.flags & lc::kCutLive))
            return out.str();
        out.str("");
    }
    return {};
}

} // namespace livecut::engine::testing
