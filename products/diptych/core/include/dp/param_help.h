// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Diptych's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against circuit.h, engine/src/engine.cpp and the shared Motion modulators (hba/core/motion.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace dp {

inline constexpr std::array<hba::core::ParamHelp, 39> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"f{n}Cutoff",
     "Moves the cutoff, tunes a comb, sweeps a vowel, sets the frequency shift or moves Kymogram’s resonances."},
    {"f{n}Res", "Sharpens a peak, feeds back a comb or shifter, or narrows Kymogram’s resonances with Transform."},
    {"f{n}Shape",
     "Sets Nitride’s tone or Phase Warp depth, blends Kymogram’s shapes, or adjusts a Studio slope or morph."},
    {"f{n}Drive",
     "Pushes the signal into a soft clip before the filter and takes four fifths of that gain back after it."},
    {"f{n}Spread",
     "Sets the cutoff apart in the two channels, up to half an octave each way, in Serial and Parallel only."},
    {"f{n}Level", "Scales the filter's output, from -24 to +12 dB, before it goes on through the circuit."},
    {"f{n}Model", "Selects one of 23 filters when Instrument is set to Studio, with a 10 ms crossfade."},
    {"f{n}Instrument",
     "Selects a Nitride or Kymogram filter, or Studio to follow the Model control and its automation."},
    {"f{n}On",
     "Takes the filter out with a 4 ms fade: a wire in Serial, a silent branch in Parallel, a dry channel otherwise."},
    {"routing",
     "Wires the two filters: one into the other, side by side and summed, one per side, or one on mid, one on side."},
    {"balance",
     "Leans the sound toward one filter; in Left/Right it balances the sides, in Mid/Side it sets the width."},
    {"link", "Makes Filter 2's cutoff move with whatever moves Filter 1's, so the two keep their interval."},
    {"mix", "Blends the dry input with the filtered signal, the two kept in phase at every setting."},
    {"inputGain", "Sets the level into the filters and the follower; the dry signal skips it."},
    {"outputGain", "Sets the level of everything that leaves, dry and filtered, before the limiter."},
    {"limit",
     "Holds sample peaks at the ceiling with a look-ahead limiter; off, only a soft clip from +6 dBFS remains."},
    {"ceiling", "Sets the highest sample peak the limiter lets out."},
    {"motion", "Scales how far all four modulators move their destinations, from still to their full depth."},
    {"envSens", "Sets how hard the follower hears its signal, so Env rises further for the same level."},
    {"envAttack", "Sets how fast Env rises toward a louder level: the time it takes to go 90% of the way."},
    {"envRelease", "Sets how fast Env falls toward a quieter level: the time it takes to go 90% of the way."},
    {"envSource", "Chooses what the follower hears: the input after Input, or the host's sidechain."},
    {"quality", "Oversamples the filters and their drives 2, 4 or 8 times: higher aliases less and costs more CPU."},
    {"glide", "Sets how long the Key source takes to slide 90% of the way to a new note."},
    {"mod{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"mod{n}On", "Starts or stops the modulator; stopped, it sends nothing to its routes."},
    {"mod{n}Rate",
     "Sets one cycle's length in note values, from 32 bars to a 1/32, in every mode but Free and Free R."},
    {"mod{n}Phase", "Sets where in its cycle the modulator starts."},
    {"mod{n}Depth", "Sets how far the modulator moves its destinations, before Motion scales it."},
    {"mod{n}Shape",
     "Picks the modulator's wave: classic shapes, eight random steps, a drawn curve, a smooth random drift or an "
     "ADSR."},
    {"mod{n}Follow", "Plays another modulator's shape, at Ratio, in place of this one's own."},
    {"mod{n}Ratio",
     "Sets how fast a following modulator runs against the one it follows, from a quarter to four times."},
    {"mod{n}Mode", "Chooses its clock: the host's timeline, a restart on each MIDI note, a one-shot envelope, or Hz, "
                   "free or restarted."},
    {"mod{n}Hz", "Sets the cycles per second in Free and Free R, from 0.05 to 20."},
    {"mod{n}Sustain", "Sets where an Envelope-mode shape holds while the note is held."},
    {"mod{n}Loop", "Repeats an Envelope-mode shape up to its sustain point while the note is held."},
    {"mod{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"mod{n}Swing", "Delays every second sixteenth in Sync and Retrig: 50% plays straight, 75% the most."},
}};

} // namespace dp
