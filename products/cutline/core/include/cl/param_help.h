// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Cutline's parameters does to the notes it sends, one sentence each (hba/core/param_help.h): the
// editor's hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is
// checked against the engine (engine/src: engine.cpp, resolve.cpp, phrase.cpp, pad_programs.cpp), hits.h,
// pad_programs.h, modulation.h and the shared lane timing the Motion modulators play (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace cl {

inline constexpr std::array<hba::core::ParamHelp, 59> kParamHelp{{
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
    {"padX", "Left to right: Repeat's loop length, Roll's rate, Density, Rate's speed, the lanes Drop keeps, or Fill's "
             "ratchets."},
    {"padY", "Bottom to top: Repeat's fall or rise, Roll's drum, Dynamics, the lanes Rate keeps, Drop's filter, or "
             "Fill's crescendo."},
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
    {"audition",
     "Plays Cutline's own kit (and the Slicer's synth) on the audio outputs; the MIDI goes out either way."},
    {"auditionGain", "Sets how loud Cutline's kit and the Slicer's synth play on the audio outputs, from -36 to 0 dB."},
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
    {"voice{n}Engine", "Picks how the drum is made: a swept oscillator, a struck body's 24 modes, tuned noise, six "
                       "metal squares or clap bursts."},
    {"voice{n}Pitch", "Sets the fundamental: the oscillator, the body's lowest mode, the noise's tone, metal's lowest "
                      "square, the clap's band."},
    {"voice{n}Decay", "Sets how long the drum takes to fall 60 dB after it is struck, from 10 ms to 4 s."},
    {"voice{n}Level",
     "Sets how loud the drum plays at full velocity, from -48 to +6 dB; lower velocities play quieter."},
    {"voice{n}Character", "Main colour: the oscillator's wave from sine to square, the body's material, the noise or "
                          "metal band, clap spacing."},
    {"voice{n}ToneA", "The oscillator's FM, the body's strike from centre to rim, noise's body, metal's ring, or the "
                      "clap's number of bursts."},
    {"voice{n}ToneB",
     "Oscillator's click, Resonator's mallet from soft to hard, Noise's snap, Metal's noise, Clap's stereo "
     "width."},
    {"voice{n}Sweep", "Starts the pitch up to 48 semitones above (or 24 below) Pitch at the hit and glides it back."},
    {"voice{n}SweepTime", "Sets how fast the Sweep falls back to Pitch: the time constant of its glide, 1 to 400 ms."},
    {"voice{n}Pan", "Places the drum from left to right, at constant power."},
    {"voice{n}Filter",
     "Sends the drum through the bus's filter, ahead of the Drive, Glue and EQ that every drum on Main plays through."},
    {"voice{n}Output", "Sends the drum through the bus to Main, which the meter reads and WAV exports use, or dry to "
                       "one of eight outputs; loading a preset leaves it alone."},
    {"busFilter", "Picks the kit filter's type: low-pass 24 or 12 dB, high-pass 24 or 12, band-pass, comb or vowel."},
    {"busCutoff", "Sets the kit filter's cutoff, from 20 Hz to 20 kHz, for the drums whose Filter is on."},
    {"busResonance", "Raises the kit filter's resonance at its cutoff, up to self-oscillation in the ladder types."},
    {"busDrive", "Pushes the kit into a tanh curve by up to 24 dB: hits near -15 dB keep their level, softer ones "
                 "rise, louder are held."},
    {"busGlue",
     "Compresses the drums on Main: the threshold falls from -6 to -24 dB and the ratio rises from 1.5 to 4."},
    {"busPump", "Ducks every other drum on Main whenever the kick plays, by up to 100%, recovering over 40 to 240 ms."},
    {"eqLowHz", "Sets the low shelf's corner, 30 to 400 Hz."},
    {"eqLowDb", "Lifts or cuts everything below the low shelf's corner, by up to 12 dB."},
    {"eqHighHz", "Sets the high shelf's corner, 2 to 16 kHz."},
    {"eqHighDb", "Lifts or cuts everything above the high shelf's corner, by up to 12 dB."},
    {"keysMode", "What notes played in do: strike their own lane, or play the Keys lane pitched, varied, rolled or "
                 "flammed by the key."},
    {"keysLane", "The drum Pitch, RND, Roll and Flam play."},
}};

} // namespace cl
