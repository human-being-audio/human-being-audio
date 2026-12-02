// SPDX-License-Identifier: GPL-3.0-or-later
// The phrase as it is cut, drawn from what the engine reports (lc::PhraseReport: every block and cut it planned, with
// where each cut reads its source, its gain, pan, pitch and gate) and, beyond the last block it has planned, from the
// forecast (forecastPhrase: the same planner with each block's values read at its own start), so the rest of the
// phrase is drawn as it will cut. One drawing serves the stage and the procedure pages.
//
// Positions are in the phrase's units (Grid: units a bar) from its first bar line, before swing, on a linear axis:
// a cut's card spans its start to its end, the part of it that sounds (its gate) is filled, and inside it is the
// stretch of input it replays, read at its rate from where its read begins. A block's first cut plays the input as
// it arrives (ink); its repeats replay that slice (the product's light). Threads tie each repeat to the slice of
// input it reads.
#pragma once

#include "theme.h"

#include "engine/PhrasePlanner.h"

#include <lc/telemetry.h>

#include <visage/graphics.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace lc::ui {

// What the editor draws for a phrase: the engine's planned blocks, then the forecast's from where they end.
struct PhrasePicture {
    PhraseReport phrase{};
    int planned = 0;   // blocks the engine planned (the rest are forecast)
    bool live = false; // the engine is cutting this phrase (false: a forecast of the next one to start)
    bool exact = true; // the forecast agrees with every block the engine planned (else only those are drawn)
};

// Forecasts, cached on their inputs (the stored values, the routes and curves, the sources as they stand, the
// phrase and where it starts), so nothing is planned again until something it reads changes.
class Forecaster {
  public:
    // The phrase cutting now (or, stopped, the phrase that will start the next time the host plays from here).
    const PhrasePicture& now(const Context& ctx);
    // The phrase that starts on the next phrase line (or this one, stopped) if `procedure` cut it, with the other
    // values as they are: what a procedure page draws. `ahead`: phrases after that one (0..2).
    const PhraseReport& with(const Context& ctx, Procedure procedure, int ahead = 0);
    // A number that changes whenever what now() or with() would draw changes.
    std::uint64_t key(const Context& ctx);

  private:
    PhrasePicture now_{};
    std::uint64_t nowKey_ = 0;
    livecut::engine::PhraseCarry nowNext_{}; // what the phrase after the one now takes over from it
    struct With {
        PhraseReport report{};
        std::uint64_t key = 0;
    };
    std::array<std::array<With, 3>, kProcedureCount> with_{};
};

Forecaster& forecaster(const Context& ctx);

// Where a phrase is drawn: its output lane (the cut cards) and, optionally, the input lane under it.
struct PhraseLayout {
    float x = 0.0f, y = 0.0f, w = 1.0f, h = 1.0f; // the cards' lane, pixels
    float inY = 0.0f, inH = 0.0f;                 // the input lane (inH 0: none)
    float units = 8.0f;                           // across the lane: the phrase's units, or more to line up rows
    float unitX(double u) const { return x + w * static_cast<float>(u) / std::max(units, 1.0e-3f); }
    double xUnit(float px) const { return (static_cast<double>(px) - x) / w * units; }
};

struct PhraseStyle {
    bool waves = true;      // draw the input each cut replays inside its card (needs the telemetry's input)
    bool threads = true;    // tie repeats to their source in the input lane
    bool labels = true;     // name blocks over their bands ("Stutter", "Roll")
    bool ruler = true;      // bar lines and numbers
    bool solid = false;     // cards filled (a page's picture, with no input to show inside them)
    float presence = 1.0f;  // the whole picture's strength
    double playhead = -1.0; // units into the phrase (negative: none)
};

// The telemetry's input level at `units` into the phrase (0..1), or a negative value where nothing was heard yet.
float inputAt(const Telemetry& t, const PhraseReport& phrase, double units);

void drawPhrase(visage::Canvas& canvas, const Context& ctx, const PhraseLayout& layout, const PhrasePicture& picture,
                const PhraseStyle& style);

// The cut under `units` (index into picture.phrase.cuts), if any.
std::optional<int> cutAt(const PhraseReport& phrase, double units);
// What a cut is and what it plays, in a line: "Repeat x3, 2 of 3: reads bar 5 beat 1.50, 100%, 20L, +7.0 st".
std::string describeCut(const PhraseReport& phrase, int cut);
// "Stutter", "Roll x0.90", "Ratchet +7 st": what a block is.
std::string blockLabel(const PhraseReport& phrase, int block);

} // namespace lc::ui
