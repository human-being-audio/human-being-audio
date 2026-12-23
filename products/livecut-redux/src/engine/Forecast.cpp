// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/Forecast.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace livecut::engine {

lc::PhraseReport forecastPhrase(const ForecastInput& in, PhraseCarry* next) {
    lc::PhraseReport report{};
    // The structure (procedure, grid, reader, seed) is never modulated; everything else a block plays (its accent
    // among it) is read at its own start, as ModulationRuntime answers the Cutter.
    const auto base = settingsFrom(in.params);
    const auto procedure = base.procedure;
    const auto family = base.fracture.procedure;
    const auto unitsPerBar = base.unitsPerBar;
    const auto rush = procedure == Procedure::rush && family == FractureProcedure::classic;
    const auto loops = procedure == Procedure::loops && family == FractureProcedure::classic;

    PhraseOrigin origin;
    origin.bar = in.bar;
    origin.startPpq = in.startPpq;
    origin.startUnits = in.startUnits;
    origin.unitsPerBar = unitsPerBar;
    origin.beatsPerBar = in.beatsPerBar;
    origin.bpm = in.bpm;
    origin.freeSec = in.freeSec;
    origin.seed = base.seed;
    const BlockSources sources{in.params, in.routes, in.curves, in.live, in.origins};

    struct Scratch {
        PhrasePlanner planner;
        std::array<Cut, maxCutsPerBlock> cuts{};
    };
    const auto scratch = std::make_unique<Scratch>();
    auto& planner = scratch->planner;
    planner.setCarry(in.carry);

    // As Cutter::startPhrase: its length from the settings at its start.
    const auto bars =
        planner.startPhrase(base.seed, in.bar, procedure, family,
                            blockSettingsAt(sources, blockPoint(origin, in.startUnits)).cut, base.performance.enabled);
    origin.bars = bars;
    startPhraseReport(report, in.bar, bars, unitsPerBar, in.beatsPerBar, in.startUnits, procedure, family,
                      base.performance);
    report.startPpq = in.startPpq;

    // As Cutter::planBlock, block after block, until a block ends within half a sample of the phrase's end.
    const auto phraseUnits = static_cast<double>(bars * unitsPerBar);
    const auto halfSample = 0.5 * in.bpm / 60.0 / in.sampleRate * unitsPerBar / in.beatsPerBar;
    auto captured = false;
    auto loopSource = 0.0;
    auto blockEnd = in.startUnits;
    for (int block = 0; block < 4096; ++block) {
        const auto blockStart = blockEnd;
        BlockContext context;
        context.unitsDone = blockStart;
        context.phraseUnits = phraseUnits;
        context.unitsPerBar = unitsPerBar;
        context.beatsPerBar = in.beatsPerBar;
        context.beatsPerSecond = in.bpm / 60.0;
        context.loopCaptured = captured;
        const auto side = blockSettingsAt(sources, blockPoint(origin, blockStart));
        const auto planned = planner.choose(context, procedure, family, side.cut, side.fracture, in.bar, false,
                                            base.performance.enabled ? &side.performance : nullptr);
        blockEnd = planned.end;
        const auto count = planner.cuts().size();
        const auto firstLevel = count > 0 ? planner.cuts().front().loopLevel : std::uint8_t{0};
        const auto committed = planner.commit({scratch->cuts.data(), scratch->cuts.size()}, family, side.accent,
                                              side.humanise, side.cut.repeatDecay, rush || loops || planned.usesInput(),
                                              base.seed, in.bar, side.crusher, side.comb);
        // Loops: a track block captures the phrase's loop as it starts, once the start of its pass was heard (as it
        // plays, for a block that starts on it; before the phrase, for a phrase begun mid-pass).
        if (loops && !captured && side.cut.loopBars > 0.0 && count > 0 && firstLevel == 0) {
            const auto pass = unitsPerBar * side.cut.loopBars;
            const auto intoPass = std::max(0.0, blockStart - pass * std::floor((blockStart + 1.0e-9) / pass));
            if (intoPass <= 0.0 || (block == 0 && in.carry.loopHeard)) {
                captured = true;
                loopSource = blockStart - intoPass;
            }
        }
        appendBlockReport(report, blockStart, planned, {scratch->cuts.data(), count}, family, side.fracture.tape,
                          committed.firstOrdinal, loopSource, false);
        if (planned.overflow || !(blockEnd > blockStart) || blockEnd >= phraseUnits - halfSample)
            break;
    }
    if (next != nullptr) {
        next->tapeSpinUp = planner.spinUpDue();
        next->loopHeard = true;
        next->fractureOrdinal = planner.nextFractureOrdinal();
    }
    return report;
}

} // namespace livecut::engine
