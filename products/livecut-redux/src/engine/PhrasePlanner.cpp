// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ported from Livecut, Copyright 2003-2004 Remy Muller: the Cutter's phrase and block planning, shared with the
// editor's forecast.

#include "engine/PhrasePlanner.h"
#include "engine/Accent.h"
#include "engine/Humanise.h"
#include "engine/ImpactEffects.h"
#include "engine/PhraseSeed.h"
#include "engine/RealtimeAssert.h"

#include <lc/slice_envelope.h>
#include <lc/telemetry.h>

#include <algorithm>
#include <cmath>

namespace livecut::engine {

static_assert(lc::BlockKind{} == lc::BlockKind::plain, "a block is plain until its procedure says otherwise");

namespace {
// The modes set a cut's pitch as a tape would. Here a repeat keeps its pitch and gives up the change of speed, and a
// halftime bar the other way round. A block's first cut plays the input as it arrives, so only halftime moves it.
void keepTime(std::span<Cut> cuts, lc::BlockKind kind) noexcept HBA_NONBLOCKING {
    if (kind == lc::BlockKind::halftime) {
        cuts.front().cents = 0.0f;
        cuts.front().read = CutRead::half;
        return;
    }
    for (std::size_t i = 1; i < cuts.size(); ++i)
        if (tapePitched(cuts[i], i))
            cuts[i].read = CutRead::keep;
}
} // namespace

CutProcedure& PhrasePlanner::procedureFor(Procedure p) noexcept HBA_NONBLOCKING {
    switch (p) {
    case Procedure::cutProc11:
        return cutProc11;
    case Procedure::warpCut:
        return warpCut;
    case Procedure::sqPusher:
        return sqPusher;
    case Procedure::bounce:
        return bounce;
    case Procedure::rush:
        return rush;
    case Procedure::loops:
        return loops;
    }

    LC_ASSERT(false);
    return cutProc11;
}

int PhrasePlanner::startPhrase(std::uint32_t seed, std::int64_t bar, Procedure procedure, FractureProcedure family,
                               const CutParameters& params, bool performing) noexcept HBA_NONBLOCKING {
    // Reseeding on every phrase makes the cuts depend only on the seed and the position.
    random.reseed(phraseSeed(seed, bar));
    impactSeed = seed;
    cutOrdinal = 0;
    if (performing)
        return 4;
    int bars = 1;
    if (family == FractureProcedure::classic)
        bars = procedureFor(procedure).choosePhraseBars(random, params);
    else {
        const CutIdentity id{seed, bar, 0, 0, 0, 1};
        const auto [minimum, maximum] = std::minmax(params.minPhraseBars, params.maxPhraseBars);
        bars = minimum + static_cast<int>(fractureDraw(id, 0x46504852415345ULL) * (maximum - minimum + 1));
    }
    return bars;
}

PlannedBlock PhrasePlanner::choose(const BlockContext& context, Procedure procedure, FractureProcedure family,
                                   const CutParameters& params, const FractureParameters& fracture,
                                   std::int64_t phraseBar, bool afterSilence,
                                   const Performance* performance) noexcept HBA_NONBLOCKING {
    PlannedBlock planned;
    if (performance != nullptr) {
        // Divide each bar equally even in odd meters. After a seek the remainder of a partial beat stays dry.
        const double span = context.unitsPerBar * .25;
        const int beat = std::clamp(static_cast<int>(std::floor(context.unitsDone / span)), 0, 15);
        const double end = (beat + 1) * span;
        const auto move = context.unitsDone > beat * span ? PerformanceMove{} : performance->move(beat, impactSeed);
        tapeSpinUpNext = false;
        list.clear();
        Cut cut;
        cut.units = end - context.unitsDone;
        cut.fade = false;
        cut.gate = move.active ? params.dutyCycle : 1.0;
        list.push_back(cut);
        planned.kind = list.kind = move.active ? lc::BlockKind::plain : lc::BlockKind::track;
        planned.end = end;
        planned.performanceBeat = beat;
        planned.move = move;
        return planned;
    }
    if (family == FractureProcedure::classic) {
        tapeSpinUpNext = false;
        procedureFor(procedure).chooseBlock(random, params, context, list);
        planned.kind = list.kind;
        if (params.stretch)
            keepTime(list, list.kind);
    } else
        planned = chooseTape(context, params, fracture.tape, phraseBar, afterSilence);
    const auto blockStart = context.unitsDone;
    const auto unitsPerBar = context.unitsPerBar;
    planned.end = blockStart + totalUnits(list);
    // The pad's Tape lays out the rest of the bar. In meters whose units per beat
    // aren't exact in binary its cuts can sum an ulp short of the line, which would leave
    // a zero-length block there, so the block ends exactly on the bar or phrase line.
    if (family == FractureProcedure::tapeCut && fracture.tape.layout == FractureParameters::Tape::Layout::stops)
        planned.end = std::min((std::floor(blockStart / unitsPerBar) + 1.0) * unitsPerBar, context.phraseUnits);
    return planned;
}

PlannedBlock PhrasePlanner::chooseTape(const BlockContext& context, const CutParameters& params,
                                       const FractureParameters::Tape& tape, std::int64_t phraseBar,
                                       bool afterSilence) noexcept HBA_NONBLOCKING {
    PlannedBlock planned;
    planned.kind = lc::BlockKind::tape;
    list.clear();
    const auto blockStart = context.unitsDone;
    const auto unitsPerBar = context.unitsPerBar;
    const auto intoBar = blockStart - std::floor(blockStart / unitsPerBar) * unitsPerBar;
    const auto remaining = std::min(unitsPerBar - intoBar, context.phraseUnits - blockStart);
    const auto unitsPerBeat = unitsPerBar / context.beatsPerBar;
    if (tape.layout == FractureParameters::Tape::Layout::stops) {
        const auto bar = phraseBar + static_cast<std::int64_t>(std::floor(blockStart / unitsPerBar));
        // A block straight after a stop's silence spins up, including after a reset.
        tapeSpinUpNext = layOutTapeStops(tape, impactSeed, bar, intoBar / unitsPerBeat, context.beatsPerBar,
                                         unitsPerBeat, remaining, tapeSpinUpNext || afterSilence, list);
        list.kind = lc::BlockKind::tape;
        return planned;
    }
    tapeSpinUpNext = false;
    constexpr std::array<double, 4> beats{.5, 1, 2, 4};
    const auto cutLength = std::min(remaining, unitsPerBeat * beats[static_cast<std::size_t>(tape.cycle)]);
    const auto count = static_cast<std::size_t>(std::ceil(remaining / cutLength - 1e-10));
    if (count > maxCutsPerBlock) {
        planned.overflow = true;
        return planned;
    }
    auto done = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const CutIdentity id{impactSeed, phraseBar, blockStart, done, i, count};
        const auto uniform = [&](double lo, double hi, std::uint64_t tag) noexcept HBA_NONBLOCKING {
            return lo + (hi - lo) * fractureDraw(id, tag);
        };
        Cut cut;
        cut.units = std::min(cutLength, remaining - done);
        cut.gate = params.dutyCycle;
        cut.amp = static_cast<float>(uniform(params.minAmp, params.maxAmp, 0x46414d50ULL));
        cut.pan = static_cast<float>(uniform(params.minPan, params.maxPan, 0x4650414eULL));
        list.push_back(cut);
        done += cut.units;
    }
    list.kind = planned.kind;
    return planned;
}

PhrasePlanner::Committed PhrasePlanner::commit(std::span<Cut> out, FractureProcedure family, float accent,
                                               double humanise, float repeatDecay, bool seamless, std::uint32_t seed,
                                               std::int64_t phraseBar, const CrusherParameters& crusherParams,
                                               const CombParameters& combParams) noexcept HBA_NONBLOCKING {
    LC_ASSERT(out.size() >= list.size());
    Committed committed;
    committed.firstOrdinal = family == FractureProcedure::classic ? cutOrdinal : fractureOrdinal;
    for (std::size_t i = 0; i < list.size(); ++i) {
        out[i] = list[i];
        if (accent > 0.0f && !seamless)
            out[i].amp *= accentGain(accent, seed, phraseBar, cutOrdinal);
        if (humanise > 0 && !seamless)
            out[i].amp *= Humanise{humanise, seed}.gain(phraseBar, cutOrdinal);
        if (repeatDecay > 0.0f && i > 0 && out[i].loopLevel == 0 &&
            !(family == FractureProcedure::tapeCut && out[i].tape != TapeMotion::cycle))
            out[i].amp *= lc::repeatDecayGain(repeatDecay, i);
        ++cutOrdinal;
    }
    if (family != FractureProcedure::classic)
        fractureOrdinal += list.size();

    // The effects get their settings before the block's first cut starts. They
    // are drawn whether or not an effect is on, so toggling one never changes the cuts.
    const auto startBits = random.uniform(crusherParams.minBits, crusherParams.maxBits);
    const auto endBits = random.uniform(crusherParams.minBits, crusherParams.maxBits);
    const auto startHz = random.uniform(crusherParams.minHz, crusherParams.maxHz);
    const auto endHz = random.uniform(crusherParams.minHz, crusherParams.maxHz);
    const auto startMs = random.uniform(combParams.minDelayMs, combParams.maxDelayMs);
    const auto endMs = random.uniform(combParams.minDelayMs, combParams.maxDelayMs);
    committed.effects = {startBits, endBits, startHz, endHz, startMs, endMs};
    return committed;
}

double cutRate(const Cut& cut, std::size_t index, FractureProcedure family, const FractureParameters::Tape& tape,
               std::uint64_t ordinal) noexcept HBA_NONBLOCKING {
    switch (family) {
    case FractureProcedure::tapeCut:
        return tapeCurveFor(tape, cut.tape, ordinal).from;
    case FractureProcedure::grainCut:
    case FractureProcedure::classic:
        break;
    }
    // As LivePlayer::startBlock plays it.
    if (cut.read != CutRead::tape)
        return cut.read == CutRead::half ? 0.5 : 1.0;
    return tapePitched(cut, index) ? std::pow(2.0, cut.cents / 1200.0) : 1.0;
}

std::uint8_t captureProcedure(Procedure procedure, FractureProcedure family,
                              const Performance& performance) noexcept HBA_NONBLOCKING {
    if (performance.enabled && performance.mode < Gesture::cutProc11)
        return static_cast<std::uint8_t>(lc::kProcedureCount + static_cast<int>(performance.mode));
    if (performance.enabled)
        return static_cast<std::uint8_t>(static_cast<int>(performance.mode) - static_cast<int>(Gesture::cutProc11));
    return family == FractureProcedure::tapeCut ? static_cast<std::uint8_t>(lc::Procedure::tape)
                                                : static_cast<std::uint8_t>(procedure);
}

void startPhraseReport(lc::PhraseReport& report, std::int64_t bar, int bars, int unitsPerBar, double beatsPerBar,
                       double startUnits, Procedure procedure, FractureProcedure family,
                       const Performance& performance) noexcept HBA_NONBLOCKING {
    report.bar = bar;
    report.bars = static_cast<std::uint16_t>(std::clamp(bars, 0, 0xffff));
    report.unitsPerBar = static_cast<std::uint16_t>(std::clamp(unitsPerBar, 0, 0xffff));
    report.beatsPerBar = static_cast<float>(beatsPerBar);
    report.startUnits = static_cast<float>(startUnits);
    report.procedure = captureProcedure(procedure, family, performance);
    report.reader = static_cast<std::uint8_t>(family);
    report.overflow = 0;
    report.blockCount = 0;
    report.cutCount = 0;
}

void changeReportGrid(lc::PhraseReport& report, int unitsPerBar, double line) noexcept HBA_NONBLOCKING {
    const auto from = static_cast<double>(std::max(report.unitsPerBar, std::uint16_t{1}));
    const auto moved = [&](float units) noexcept HBA_NONBLOCKING {
        return static_cast<float>(static_cast<double>(units) * unitsPerBar / from);
    };
    report.unitsPerBar = static_cast<std::uint16_t>(std::clamp(unitsPerBar, 0, 0xffff));
    report.startUnits = moved(report.startUnits);
    for (std::size_t c = 0; c < report.cutCount; ++c) {
        auto& cut = report.cuts[c];
        cut.start = moved(cut.start);
        cut.units = moved(cut.units);
        cut.source = moved(cut.source);
    }
    for (std::size_t b = 0; b < report.blockCount; ++b) {
        auto& block = report.blocks[b];
        block.start = moved(block.start);
        block.end = moved(block.end);
    }
    // Blocks follow one another, so only the last can reach past the line.
    const auto end = static_cast<float>(line);
    if (report.blockCount == 0 || report.blocks[report.blockCount - 1u].end <= end)
        return;
    auto& last = report.blocks[report.blockCount - 1u];
    last.end = end;
    while (last.cutCount > 0 && report.cuts[report.cutCount - 1u].start >= end) {
        --last.cutCount;
        --report.cutCount;
    }
    if (last.cutCount > 0) {
        auto& cut = report.cuts[report.cutCount - 1u];
        cut.units = std::min(cut.units, end - cut.start);
    } else {
        --report.blockCount;
    }
}

ReportPlace appendBlockReport(lc::PhraseReport& report, double start, const PlannedBlock& plan,
                              std::span<const Cut> cuts, FractureProcedure family, const FractureParameters::Tape& tape,
                              std::uint64_t firstOrdinal, double loopSource, bool planned) noexcept HBA_NONBLOCKING {
    ReportPlace place;
    if (report.blockCount >= lc::kMaxPhraseBlocks) {
        report.overflow = 1;
        return place;
    }
    place.block = report.blockCount;
    place.firstCut = report.cutCount;
    auto& block = report.blocks[report.blockCount++];
    block.start = static_cast<float>(start);
    block.end = static_cast<float>(plan.end);
    block.firstCut = report.cutCount;
    block.kind = plan.kind;
    block.reader = plan.usesInput() ? 0 : static_cast<std::uint8_t>(family);
    block.planned = planned ? 1 : 0;
    block.performanceBeat = static_cast<std::int8_t>(plan.performanceBeat);
    block.gesture = plan.move.active ? static_cast<std::uint8_t>(plan.move.mode) : 0;
    block.variant = static_cast<std::uint8_t>(plan.move.variant);
    block.x = plan.move.x;
    block.y = plan.move.y;
    auto into = 0.0;
    for (std::size_t i = 0; i < cuts.size(); ++i) {
        if (report.cutCount >= lc::kMaxPhraseCuts) {
            report.overflow = 1;
            break;
        }
        const auto& cut = cuts[i];
        const auto at = start + into;
        // A cut replays its block from its start; a Loops replay reads the phrase's loop; Tape's motions follow
        // the track from each cut's own start.
        const auto replay = cut.loopLevel > 0;
        const auto motion = family == FractureProcedure::tapeCut && cut.tape != TapeMotion::cycle;
        const auto live = !replay && (i == 0 || motion);
        auto& out = report.cuts[report.cutCount++];
        out.start = static_cast<float>(at);
        out.units = static_cast<float>(cut.units);
        out.gate = static_cast<float>(cut.gate);
        out.source = static_cast<float>(replay ? loopSource : live ? at : start);
        out.amp = cut.amp;
        out.pan = cut.pan;
        out.cents = cut.cents;
        out.rate = static_cast<float>(cutRate(cut, i, family, tape, firstOrdinal + i));
        out.block = static_cast<std::uint8_t>(place.block);
        out.repeat = static_cast<std::uint8_t>(std::min<std::size_t>(i, 0xff));
        out.flags = live ? lc::kCutLive : 0;
        out.loopLevel = cut.loopLevel;
        ++place.cutCount;
        into += cut.units;
    }
    block.cutCount = static_cast<std::uint16_t>(place.cutCount);
    return place;
}

} // namespace livecut::engine
