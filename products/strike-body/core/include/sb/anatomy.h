// SPDX-License-Identifier: AGPL-3.0-or-later
// The hit's anatomy: what Strike Body plays, as frequency over time. Two readers, one truth:
// - `Anatomy` is the hit as the engine renders it from the parameters as set (Main, full velocity) and
//   measured: each layer's energy per cell of a square-root time axis and a log frequency axis, the layers'
//   first milliseconds as waveforms, and the body's measured pitch. The engine renders it off the audio thread
//   (sb::renderAnatomy in engine/include/sb/anatomy_render.h); the editor draws it as the stage's ground.
// - The functions below are what the formulas say each layer does (its pitch, its modes, its band, its
//   decay). The editor draws them as the lines you drag; tests hold them to the measured anatomy.
#pragma once

#include "sb/params.h"

#include <hba/dsp/hit_grid.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace sb {

// The velocity of the hit the stage shows: what the anatomy is rendered at, what Strike, a loaded preset and a
// starting point play, and what the dragged WAV holds, so what is heard is what is drawn.
inline constexpr float kShownVelocity = 1.0f;

struct Anatomy {
    // The studio's hit grid (hba/dsp/hit_grid.h): square-root time columns from 0 to `seconds`, log rows.
    static constexpr int kColumns = hba::dsp::hit::kColumns;
    static constexpr int kRows = hba::dsp::hit::kRows;
    static constexpr float kLowHz = hba::dsp::hit::kLowHz;
    static constexpr float kHighHz = hba::dsp::hit::kHighHz;
    static constexpr float kFloorDb = hba::dsp::hit::kFloorDb;
    static constexpr int kOnset = 288; // the first kOnsetMs, evenly spaced, for the alignment lanes
    static constexpr float kOnsetMs = 12.0f;

    enum Layer : int { body, shell, wire, sum, layerCount }; // `wire` is the wire and the click together

    // Where the time axis ends: when the whole hit has fallen 60 dB below its peak, held to 0.1..2 s.
    float seconds = 1.0f;
    float sampleRate = 48000.0f;
    // Each layer's level per cell (column * kRows + row), in dB re the sum's loudest cell, floored at kFloorDb.
    std::array<std::array<float, kColumns * kRows>, layerCount> db{};
    // Each layer's first kOnsetMs as it plays (alignment and inversion applied), re the sum's peak there.
    std::array<std::array<float, kOnset>, layerCount> onset{};
    // The body's measured pitch per column (Hz), 0 where the body is more than 60 dB under its peak.
    std::array<float, kColumns> bodyHz{};
    // What it was rendered from (parameters, routes, curves, rate), so a reader knows when it is current.
    std::uint64_t key = 0;
    // The layers' offsets it was rendered with (ms), so the alignment lanes move a lane by what has changed since.
    float shellOffsetMs = 0.0f;
    float wireOffsetMs = 0.0f;

    static constexpr float columnU(int column) { return hba::dsp::hit::columnU(column); }
    float columnSeconds(int column) const { return seconds * columnU(column) * columnU(column); }
    static float rowHz(int row) { return hba::dsp::hit::rowHz(row); }
    float at(Layer layer, int column, int row) const {
        return db[static_cast<std::size_t>(layer)][static_cast<std::size_t>(column * kRows + row)];
    }
};

// What the formulas say, for a hit at full force (Force 1, as the default route gives at full velocity) with these
// parameters, on Main unless `art` says otherwise (Ghost, Rim and Roll shift the shell's pitch and strike and
// shorten the decays: sb::profileFor). Humanize's per-hit spread is not included.
//
// `p` is the parameters AS PLAYED: with the performance parameters' moves (Punch, Tight, Metal, Smack) already
// applied, which these functions never apply again. At rest that is sb::playedParams(set) (sb/performance.h);
// while a hit sounds it is the engine's telemetry `played`, which also has the routes applied. Times are read as
// played (a decay as its -60 dB time, Tight and Metal included). Defined in core/src/anatomy.cpp.
namespace anatomy {

// The body's pitch (Hz) `seconds` after the hit: the drop falling to the body note.
double bodyPitchHz(const Params& p, double seconds, Articulation art = Articulation::main);
// The body's level `seconds` after the hit, in dB re its peak (its envelope; Body Decay is its -60 dB point), through
// the output's DC blocker at the pitch it has then.
double bodyLevelDb(const Params& p, double seconds, Articulation art = Articulation::main);

struct Mode {
    double hz = 0.0;         // where it rings
    double weightDb = -90.0; // how loud the strike makes it, re the loudest mode (-90: not played)
    double tauSeconds = 0.0; // its envelope's time constant
};
// The shell's modes for this strike, at this rate (modes above the engine's ceiling are not played).
std::array<Mode, kModeCount> shellModes(const Params& p, double sampleRate, Articulation art = Articulation::main);
// The shell's root (Hz): Body Hz tuned by Shell Tune (and the articulation's shift), as the engine clamps it.
double shellRootHz(const Params& p, Articulation art = Articulation::main);

// The wire band's edges (Hz): where its filter is 6 dB under its peak, at this rate. Crushed Metal includes its
// sample-and-hold's roll-off; an edge the band never falls 6 dB before is Nyquist (or the lowest audible 20 Hz).
std::pair<double, double> wireBandHz(const Params& p, double sampleRate, Articulation art = Articulation::main);
// The wire's level `seconds` after the hit, in dB re its peak: its decay, and the duck the hit cuts into it (the
// sympathetic buzz's coupling to the head is not included: it follows the shell and body as they play).
double wireLevelDb(const Params& p, double seconds, Articulation art = Articulation::main);
// How long the click sounds (s): where its expected level (its burst and noise through its filter) falls 60 dB under
// its peak. Where it centres (Hz): the centre of its energy in log frequency over Click Tone +-1 octave, its
// filter (symmetric about Click Tone) tilted by its excitation.
double clickSeconds(const Params& p, Articulation art = Articulation::main);
double clickHz(const Params& p, Articulation art = Articulation::main);

} // namespace anatomy

} // namespace sb
