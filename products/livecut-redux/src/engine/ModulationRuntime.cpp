// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/ModulationRuntime.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace livecut::engine {

void ModulationRuntime::prepare(double rate) noexcept {
    sampleRate = rate > 0.0 ? rate : 48000.0;
    havePhrase = false;
    modPlayback = {};
    now = {};
    routeSends = {};
}

void ModulationRuntime::setParams(const lc::Params& params) noexcept HBA_NONBLOCKING { patch = params; }

void ModulationRuntime::setRoutes(const lc::ModRoutes& routes) noexcept HBA_NONBLOCKING { matrix = routes; }

void ModulationRuntime::setCurves(const lc::ModCurves& curves) noexcept HBA_NONBLOCKING { shapes = curves; }

void ModulationRuntime::setPerformance(double newWheel, double newPressure, double newSlide) noexcept HBA_NONBLOCKING {
    const auto held = [](double v, double low) noexcept HBA_NONBLOCKING {
        return static_cast<double>(static_cast<float>(std::isfinite(v) ? std::clamp(v, low, 1.0) : 0.0));
    };
    wheel = held(newWheel, 0.0);
    pressure = held(newPressure, 0.0);
    slide = held(newSlide, -1.0);
}

void ModulationRuntime::beginBlock(const Host& block, const Cutter& cutter) noexcept HBA_NONBLOCKING {
    host = block;
    // The host's bar lines, counted as the Cutter counts them (a position past its bar is in the next).
    const auto beatsPerBar = block.timing.beatsPerBar > 0.0 ? block.timing.beatsPerBar : 4.0;
    const auto barsOver = std::floor(block.position.beatsIntoBar / beatsPerBar);
    hostBar = block.position.bar + static_cast<std::int64_t>(barsOver);
    hostBarPpq = block.ppq - (block.position.beatsIntoBar - barsOver * beatsPerBar);

    // The clocks at the block's start: the phrase's, while the Cutter cuts the phrase this runtime answered for.
    const auto inPhrase = havePhrase && cutter.isCutting() && cutter.phraseStartBar() == origin.bar;
    lc::PhraseClock clock;
    clock.hostPpq = block.ppq;
    clock.freeSec = static_cast<double>(block.frame) / sampleRate;
    auto share = 0.0;
    if (inPhrase) {
        const auto unitsPerBar = static_cast<double>(std::max(origin.unitsPerBar, 1));
        const auto since = std::max(0.0, cutter.logicalPositionInPhrase() - origin.startUnits);
        clock.phrasePpq = since * origin.beatsPerBar / unitsPerBar;
        clock.phraseSec = origin.bpm > 0.0 ? clock.phrasePpq * 60.0 / origin.bpm : 0.0;
        clock.phraseBar = origin.bar;
        const auto span = static_cast<double>(origin.bars) * unitsPerBar - origin.startUnits;
        share = span > 0.0 ? std::clamp(since / span, 0.0, 1.0) : 0.0;
    }
    clockNow = clock;

    // Every source as it stands. The modulators read the routes with their own sends from the block before.
    for (int k = 0; k < lc::kMacroCount; ++k)
        now[static_cast<std::size_t>(lc::macroSource(k))] = static_cast<double>(patch[lc::macroParam(k)]);
    now[static_cast<std::size_t>(lc::ModSource::wheel)] = wheel;
    now[static_cast<std::size_t>(lc::ModSource::pressure)] = pressure;
    now[static_cast<std::size_t>(lc::ModSource::slide)] = slide;
    now[static_cast<std::size_t>(lc::ModSource::phrase)] = share;
    now[static_cast<std::size_t>(lc::ModSource::random)] =
        inPhrase ? lc::phraseRandomLevel(origin.seed, origin.bar) : 0.0;
    liveMods = hba::core::runModulators<lc::Motion>(patch, matrix, shapes, lc::laneClock(clockNow), now, &modPlayback);
    // Held as floats, as the telemetry carries them.
    for (auto& value : now)
        value = static_cast<double>(static_cast<float>(value));
    blockTimed = blockTimedParams(patch, matrix, now, &routeSends);
    blockSettings = settingsFrom(blockTimed);
}

Cutter::CutSideSettings ModulationRuntime::at(const Cutter::BlockPlanPoint& point) noexcept HBA_NONBLOCKING {
    if (point.phraseStart || !havePhrase || point.phraseBar != origin.bar) {
        // A new phrase: its bar line on the host's timeline, and the free clock at its first block.
        origin.bar = point.phraseBar;
        origin.startPpq = hostBarPpq + static_cast<double>(point.phraseBar - hostBar) * point.beatsPerBar;
        origin.beatsPerBar = point.beatsPerBar;
        origin.bpm = point.bpm;
        origin.freeSec = static_cast<double>(point.frame) / sampleRate;
        origin.seed = static_cast<std::uint32_t>(patch.whole(lc::ParamId::seed));
        havePhrase = true;
    }
    // A new Grid lands on a bar line inside the phrase and counts all of it in its own units.
    origin.startUnits = point.phraseStartUnits;
    origin.unitsPerBar = point.unitsPerBar;
    origin.bars = point.phraseBars; // 0 while its length is being drawn
    const BlockSources in{patch, matrix, shapes, now, motionOrigins(liveMods, clockNow.phraseBar)};
    lastHit = blockParamsAt(in, blockPoint(origin, point.startUnits));
    return cutSide(settingsFrom(lastHit));
}

lc::Params ModulationRuntime::played() const noexcept HBA_NONBLOCKING {
    auto out = blockTimed;
    for (const auto& dest : lc::kModDests)
        if (dest.timing == hba::core::ModTiming::hit)
            out[dest.param] = lastHit[dest.param];
    return out;
}

ForecastInput ModulationRuntime::forecastInput(const lc::PhraseReport& report,
                                               const PhraseCarry& carry) const noexcept {
    ForecastInput in;
    in.params = patch;
    in.routes = matrix;
    in.curves = shapes;
    in.live = now;
    in.origins = motionOrigins(liveMods, clockNow.phraseBar);
    in.bar = report.bar;
    const auto same = havePhrase && report.bar == origin.bar;
    in.beatsPerBar = same ? origin.beatsPerBar : static_cast<double>(report.beatsPerBar);
    in.startUnits = same ? origin.startUnits : static_cast<double>(report.startUnits);
    in.startPpq = same ? origin.startPpq : hostBarPpq + static_cast<double>(report.bar - hostBar) * in.beatsPerBar;
    in.bpm = same ? origin.bpm : host.timing.bpm;
    // The free clock at the phrase's start: its own, or, for one still to come, the clock this block started on
    // carried on to it at this tempo.
    in.freeSec =
        same ? origin.freeSec
             : clockNow.freeSec +
                   (in.startPpq + in.startUnits * in.beatsPerBar / std::max(report.unitsPerBar, std::uint16_t{1}) -
                    host.ppq) *
                       60.0 / std::max(in.bpm, 1.0e-9);
    in.sampleRate = sampleRate;
    in.carry = carry;
    return in;
}

} // namespace livecut::engine
