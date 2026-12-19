// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Pole Field's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against engine/src/engine.cpp, engine/src/pole_zero.h, engine/src/fold.h, core/src/lattice_eval.cpp,
// core/src/response.cpp and the shared Motion modulators (hba/core/motion.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace pf {

inline constexpr std::array<hba::core::ParamHelp, 47> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"morphX", "Glides every pole and zero between the shapes on the cube's left corners and those on its right."},
    {"morphY", "Glides every pole and zero between the shapes on the cube's upper corners and those on its lower."},
    {"morphZ", "Glides every pole and zero from the shapes on the cube's front corners (0) to those on its back."},
    {"freq", "Shifts every pole and zero together, up to four octaves either way, so the whole shape moves in pitch."},
    {"res",
     "Sharpens every section's resonance, from broad at 0 to ringing at 100%, turning the level down as it rises."},
    {"transform",
     "Warps where each zero sits against its pole, tilting every section: positive moves them apart, negative closer."},
    {"spread",
     "Shifts alternate sections up in one channel and down in the other, up to 5 semitones, widening Stereo routing."},
    {"mix",
     "Blends the dry input with the filtered sound and sub; the dry is kept in time and skips Input and Output."},
    {"cube",
     "Picks the eight filter shapes the morph moves through; on Imprint Cube, an imprinted front corner plays."},
    {"topology",
     "Runs the sections in one chain, in two interleaved chains summed, or as band-passes summed side by side."},
    {"stages", "Sets how many poles play, 4 to 14 (two to seven sections), fading sections in and out as it changes."},
    {"stereoMode",
     "Filters both channels, only the mid or only the side, letting the other through untouched; a change crossfades."},
    {"drive",
     "Pushes the signal up to 24 dB harder into the shaper, the shaped sound fully in by 25%; at 0 the shaper is out."},
    {"asym",
     "Biases the shaper so one half of the wave clips harder than the other, adding even harmonics; needs Drive."},
    {"foldType", "Picks the shaper's curve, from tube and hard clip to wavefolders, a wrap and a rectifier."},
    {"drivePos",
     "Places the shaper before the sections, as two shapers inside the chain, or after them; a change crossfades."},
    {"fmAmount",
     "Moves every section's frequency at audio rate with the FM source, up to 2.2 octaves either way at full scale."},
    {"subLock", "Splits off the low end under Sub Split and keeps it mono, out of the filter and the drive."},
    {"subSplit", "Sets the crossover under which Sub Lock keeps the low end mono and unfiltered, from 40 to 250 Hz."},
    {"fit", "Turns the locked sub's phase against the filtered sound, to line the two up; only with Sub Lock on."},
    {"inputGain", "Sets the level into the filter, the drive, FM and the follower; the dry signal skips it."},
    {"outputGain", "Sets the level of the filtered sound and the sub, before Mix and the limiter; the dry skips it."},
    {"limit",
     "Holds sample peaks at the ceiling with a look-ahead limiter and soft clip; off, a soft clip from +6 dBFS stays."},
    {"ceiling", "Sets the highest sample peak the limiter lets out while Limit is on."},
    {"motion", "Scales how far all four modulators move their destinations, from still to their full depth."},
    {"envSens", "Sets how hard the follower hears its signal, so Env rises further for the same level."},
    {"envAttack", "Sets how fast Env rises toward a louder level: the time it takes to go 90% of the way."},
    {"envRelease", "Sets how fast Env falls toward a quieter level: the time it takes to go 90% of the way."},
    {"mod{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"quality", "Oversamples the filter and drive 2, 4 or 8 times: higher aliases less, costs more CPU, adds latency."},
    {"glide", "Sets how long the Key source takes to slide 90% of the way to a new note; the first glides from F1."},
    {"fmSource",
     "Chooses what drives FM: the input after Input, the sidechain summed to mono, or a sine at F1 moved by Freq."},
    {"envSource", "Chooses what the follower hears: the input after Input, or the host's sidechain."},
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

} // namespace pf
