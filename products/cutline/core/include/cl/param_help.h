// SPDX-License-Identifier: AGPL-3.0-or-later
// What each of Cutline's parameters does to the notes it sends, one sentence each (hba/core/param_help.h): the
// editor's hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is
// checked against the engine (engine/src: engine.cpp, resolve.cpp, phrase.cpp, pad_programs.cpp), hits.h,
// pad_programs.h, modulation.h and the shared lane timing the Motion modulators play (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace cl {

inline constexpr std::array<hba::core::ParamHelp, 35> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"density", "Brings in Groove steps from 0 to 50% and Detail steps from 50 to 100%, strongest beats first; Core "
                "always plays."},
    {"swing", "Delays every second 16th by up to a 32nd note: 67% plays a triplet shuffle, 100% a dotted one."},
    {"dynamics", "Scales each velocity's distance from 64: halved at 0%, as drawn at 50%, 1.5 times at 100%; not Roll "
                 "or Clip Slice."},
    {"velocity", "Multiplies velocities after Dynamics, up to double, never below 1 or above 127; Roll and Clip Slice "
                 "keep theirs."},
    {"gateLen", "Sets drum notes 0.12 to 0.26 beats long, open hat and perc B a fixed 0.36, and lengthens the Slicer's "
                "held notes."},
    {"shiftMs",
     "Sends every note and controller up to 25 ms early (negative) or late (positive) against the host's beat."},
    {"fillEvery",
     "Plays the drawn fill over the end of every 2nd, 4th, 8th or 16th bar, counting from the song's first bar."},
    {"fillNow", "Plays the drawn fill over the end of every bar while it is on, as the Fill pad does."},
    {"scene",
     "Switches to another of four drawn patterns: at once when stopped, otherwise on the next Scene quantize step."},
    {"seqRate", "Plays the pattern and the Slicer at half, the same or double the host's tempo."},
    {"sceneQuantize",
     "Holds a scene change until the next 16th, beat or four-beat bar of the host's timeline, or makes it at once."},
    {"engineMode",
     "Plays the eight-lane drum grid, or turns the MIDI notes you play into chopped, strummed or arpeggiated parts."},
    {"noteMap", "Picks the MIDI note each lane sends from ten layouts for drum racks, kits and samplers; a lane's own "
                "note overrides it."},
    {"slicerStyle", "Plays gate steps as chords, strums, arpeggio notes or stabs over a kick-led bass; Clip Slice "
                    "loops what you played."},
    {"strumMs", "Sets the gap between a strummed chord's notes, 0 to 45 ms, in Strum / Flam and on flam steps; Bass / "
                "Stab uses 45%."},
    {"slicerLatch",
     "Keeps the Slicer playing the last notes you held after you let go; the next notes you play replace them."},
    {"padProgram", "Chooses what the PLAY pad does: loop a slice, roll a drum, set Density, change speed, drop lanes "
                   "or play the fill."},
    {"padX",
     "Left to right: Repeat's loop length, Roll's rate, Density, Rate's speed, or which lanes Drop lets through."},
    {"padY",
     "Bottom to top: Repeat's note length, Roll's drum, Dynamics on the Density pad, or which lanes Rate keeps."},
    {"padTouch", "Engages the pad's program, on the next 16th while playing, and lets go of it at once when off unless "
                 "Hold is on."},
    {"padHold",
     "Keeps the pad's program engaged without a touch until switched off, taking over on the next 16th while playing."},
    {"padMidi",
     "Lets MIDI notes C4 to F4 engage Repeat, Roll, Density, Rate, Drop and Fill while held, in Drums mode."},
    {"padCcMode",
     "Sends the engaged pad's position as MIDI: Y on CC74 or channel pressure, X on CC1, or Y nudging velocity ±22."},
    {"ccThinMs",
     "Spaces Motion and pad CC, pressure and bend messages 1, 2, 4 or 8 ms apart, sending only values that change."},
    {"audition", "Plays a built-in drum kit and synth on the audio output so its notes can be heard; the MIDI goes out "
                 "either way."},
    {"auditionGain", "Sets how loud the built-in kit and synth play on the audio output, from -36 to 0 dB."},
    {"motion{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"motion{n}Phase", "Starts each cycle further into the shape: 90° begins a quarter of the way in, 180° halfway."},
    {"motion{n}Swing",
     "Delays every second 16th of the shape: 50% plays straight, 67% a triplet shuffle, 75% the most."},
    {"motion{n}Depth",
     "Scales how far the modulator moves its routes and its MIDI send; below zero it plays the shape upside down."},
    {"motion{n}Shape", "Picks the modulator's wave: sine, triangle, a ramp up or down, square, eight fixed random "
                       "steps, or a drawn curve."},
    {"motion{n}Length", "Sets one cycle's length in note values, from 32 bars to a 1/32, before Feel and Speed."},
    {"motion{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"motion{n}Send", "Sends the modulator straight out as MIDI CC74, CC1, CC11, CC71, channel pressure or pitch bend, "
                      "besides its routes."},
}};

} // namespace cl
