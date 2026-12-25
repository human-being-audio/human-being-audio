// SPDX-License-Identifier: GPL-3.0-or-later
// How a phrase is planned, block by block: its length, each block's cuts and kind, their accents and the effects'
// draws. The Cutter plans what it plays with it, and the editor's forecast (Forecast.h) plans what it draws with it,
// so the phrase on screen is the phrase that plays ("one table, two readers"). Its report (PhraseReport, as the
// editor draws it) is written by appendBlockReport, for both.
#pragma once

#include "engine/Cut.h"
#include "engine/CutProcedures.h"
#include "engine/Effects.h"
#include "engine/Fracture.h"
#include "engine/Performance.h"
#include "engine/Random.h"
#include "hba/dsp/nonblocking.h"

#include <array>
#include <cstdint>
#include <span>

// lc/telemetry.h, declared here so the Cutter's header (which the plug-in's sources include) stays free of the
// parameter table's headers.
namespace lc {
enum class BlockKind : std::uint8_t;
struct PhraseReport;
} // namespace lc

namespace livecut::engine {

enum class Procedure { cutProc11, warpCut, sqPusher, bounce, rush, loops };

// What a phrase takes over from the one before it, beyond its seed and its bar: what the Cutter knows from playing.
struct PhraseCarry {
    // Tape stops: the phrase opens with a spin-up (the phrase before ended in a stop's silence).
    bool tapeSpinUp = false;
    // Loops: the start of the pass the phrase begins in was heard in this transport epoch, so the phrase captures
    // its loop (false after a transport start, a loop or a jump that lands mid-pass).
    bool loopHeard = true;
    // Tape: the ordinal of the phrase's first cut (Tape's Alternate swaps the speeds of odd ones).
    std::uint64_t fractureOrdinal = 0;
    bool operator==(const PhraseCarry&) const = default;
};

struct PlannedBlock {
    PerformanceMove move;
    int performanceBeat = -1;
    bool usesInput() const noexcept HBA_NONBLOCKING { return performanceBeat >= 0; }
    double end = 0.0;
    lc::BlockKind kind{};
    bool overflow = false; // a reader asked for more cuts than a block holds: the block is empty
};

class PhrasePlanner {
  public:
    CutProcedure& procedureFor(Procedure) noexcept HBA_NONBLOCKING;

    // Reseeds for the phrase that starts on `bar` (so its cuts depend only on the seed and the bar) and draws its
    // length in bars.
    int startPhrase(std::uint32_t seed, std::int64_t bar, Procedure, FractureProcedure, const CutParameters&,
                    bool performing = false) noexcept HBA_NONBLOCKING;

    // Chooses the block that starts `context.unitsDone` into the phrase: its cuts (cuts()), its kind and its end.
    // `afterSilence`: Tape stops, the frame before the block was a stop's silence.
    PlannedBlock choose(const BlockContext& context, Procedure, FractureProcedure, const CutParameters&,
                        const FractureParameters&, std::int64_t phraseBar, bool afterSilence,
                        const Performance* performance = nullptr) noexcept HBA_NONBLOCKING;

    // Commits the chosen block: its cuts as they play into `out` (accented and humanised unless the block is seamless,
    // Rush's or Loops'), counted, and the crusher's and comb's draws for it, which are made whether or not either is
    // on.
    struct Committed {
        std::uint64_t firstOrdinal = 0;
        std::array<double, 6> effects{};
    };
    Committed commit(std::span<Cut> out, FractureProcedure, float accent, double humanise, float repeatDecay,
                     bool seamless, std::uint32_t seed, std::int64_t phraseBar, const CrusherParameters&,
                     const CombParameters&) noexcept HBA_NONBLOCKING;

    const CutList& cuts() const noexcept HBA_NONBLOCKING { return list; }
    // The seed the phrase started with: Tape's draws and the effects' cut identities use it.
    std::uint32_t phraseImpactSeed() const noexcept HBA_NONBLOCKING { return impactSeed; }

    // A performance can change the next beat's seed without restarting a four-bar take.
    void setPerformanceSeed(std::uint32_t seed) noexcept HBA_NONBLOCKING { impactSeed = seed; }

    // A reset of rendering: the fracture ordinals restart and no spin-up is due.
    void resetRendering() noexcept HBA_NONBLOCKING {
        fractureOrdinal = 0;
        tapeSpinUpNext = false;
    }
    void forgetSpinUp() noexcept HBA_NONBLOCKING { tapeSpinUpNext = false; }
    bool spinUpDue() const noexcept HBA_NONBLOCKING { return tapeSpinUpNext; }
    std::uint64_t nextFractureOrdinal() const noexcept HBA_NONBLOCKING { return fractureOrdinal; }
    void setCarry(const PhraseCarry& carry) noexcept HBA_NONBLOCKING {
        tapeSpinUpNext = carry.tapeSpinUp;
        fractureOrdinal = carry.fractureOrdinal;
    }

  private:
    PlannedBlock chooseTape(const BlockContext&, const CutParameters&, const FractureParameters::Tape&,
                            std::int64_t phraseBar, bool afterSilence) noexcept HBA_NONBLOCKING;

    Random random;
    CutProc11 cutProc11;
    WarpCut warpCut;
    SQPusher sqPusher;
    Bounce bounce;
    Rush rush;
    Loops loops;
    CutList list;
    std::uint64_t cutOrdinal = 0;
    std::uint64_t fractureOrdinal = 0; // independent of the phrase-local accent ordinal
    bool tapeSpinUpNext = false;       // the pad's Tape: the block before ended in a stop
    std::uint32_t impactSeed = 1;
};

// A cut's read speed as it plays: a classic cut's pitch (a block's first cut plays the input live, so it honours
// only a pitch below the original), a tape's speed at its start.
double cutRate(const Cut&, std::size_t index, FractureProcedure, const FractureParameters::Tape&,
               std::uint64_t ordinal) noexcept HBA_NONBLOCKING;

// The procedure written to both the bar and the phrase captures.
std::uint8_t captureProcedure(Procedure, FractureProcedure, const Performance&) noexcept HBA_NONBLOCKING;

// Where a phrase's report begins: its bar, length, grid and procedure, no blocks yet.
void startPhraseReport(lc::PhraseReport&, std::int64_t bar, int bars, int unitsPerBar, double beatsPerBar,
                       double startUnits, Procedure, FractureProcedure, const Performance&) noexcept HBA_NONBLOCKING;

// The phrase so far counted in a new Grid's units, from the bar line it lands on, `line` of those units in: a block
// still playing there ends on it.
void changeReportGrid(lc::PhraseReport&, int unitsPerBar, double line) noexcept HBA_NONBLOCKING;

// Appends a planned block (`cuts` as they play, `start` units into the phrase) to `report`, as far as it fits.
// `loopSource`: Loops, where its replays read (units into the phrase). Returns the block's index in the report and
// its first cut's, or -1 when it did not fit.
struct ReportPlace {
    int block = -1;
    int firstCut = 0;
    int cutCount = 0;
};
ReportPlace appendBlockReport(lc::PhraseReport&, double start, const PlannedBlock&, std::span<const Cut> cuts,
                              FractureProcedure, const FractureParameters::Tape&, std::uint64_t firstOrdinal,
                              double loopSource, bool planned) noexcept HBA_NONBLOCKING;

} // namespace livecut::engine
