// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Drive Braid's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against circuit.h, engine/src/engine.cpp and the shared Motion modulators (hba/core/motion.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace xd {

inline constexpr std::array<hba::core::ParamHelp, 52> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"lowMid", "Adds only the extra distortion created when Low and Mid hit the curve together."},
    {"lowHigh", "Adds distortion from Low and High together, keeping Mid out of this pairing."},
    {"midHigh", "Lets the midrange interact with the highs without bringing in the low band."},
    {"trio", "Adds what remains of whole-bus distortion after all single bands and pairs have been removed."},
    {"drive", "Pushes every band and every combination further into the same curve."},
    {"shape", "Picks one curve for all bands and their interactions, including your own in Draw."},
    {"point{n}", "Sets the output at one fixed input on the drawn curve, from left to right with zero pinned."},
    {"edge", "Tightens the knee of the selected factory curve."},
    {"bias", "Bends one half of each cycle further than the other to add even harmonics."},
    {"fold", "Turns the loudest peaks back through zero and reverses their polarity."},
    {"lowSplit", "Sets the crossover between Low and Mid, before distortion."},
    {"highSplit", "Sets the crossover between Mid and High, before distortion."},
    {"lowFeed", "Drives Low and every interaction involving it."},
    {"midFeed", "Drives Mid and every interaction involving it."},
    {"highFeed", "Drives High and every interaction involving it."},
    {"lowWet", "Blends the clean Low band into its distorted return, keeping its drive into the links."},
    {"midWet", "Blends the clean Mid band into its distorted return, keeping its drive into the links."},
    {"highWet", "Blends the clean High band into its distorted return, keeping its drive into the links."},
    {"lowOut", "Scales the blended Low band alone, leaving its interactions untouched."},
    {"midOut", "Scales the blended Mid band alone, leaving its interactions untouched."},
    {"highOut", "Scales the blended High band alone, leaving its interactions untouched."},
    {"solo", "Auditions a single blended band or interaction alone, before the return levels, links and Mix."},
    {"monitor", "With Listen on Mix, hear the weighted links or the difference from the phase-matched dry signal."},
    {"spread", "Narrows or widens only the interactions, from mono to twice their original side level."},
    {"trim", "Takes this fraction of Drive back off the wet level after distortion."},
    {"mix", "Blends the phase-matched dry and wet paths when Listen is on Mix."},
    {"inputGain", "Sets the level into the shaper and the input follower, leaving the dry signal alone."},
    {"outputGain", "Sets the level of everything that leaves, dry and wet, before the limiter."},
    {"limit",
     "Holds sample peaks at the ceiling with a look-ahead limiter; off, only a soft clip from +6 dBFS remains."},
    {"ceiling", "Sets the highest sample peak the limiter lets out."},
    {"motion", "Scales how far all four modulators move their destinations, from still to their full depth."},
    {"envSens", "Sets how hard the follower hears its signal, so Env rises further for the same level."},
    {"envAttack", "Sets how fast Env rises toward a louder level: the time it takes to go 90% of the way."},
    {"envRelease", "Sets how fast Env falls toward a quieter level: the time it takes to go 90% of the way."},
    {"envSource", "Chooses what the follower hears: the input after Input, or the host's sidechain."},
    {"quality", "Oversamples the crossover and shaper 2, 4 or 8 times: higher aliases less and costs more CPU."},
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

} // namespace xd
