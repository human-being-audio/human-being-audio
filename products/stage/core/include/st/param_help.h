// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Stage's parameters does to the picture, one sentence each (hba/core/param_help.h): the editor's hover
// text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked against
// engine/src/ear.cpp, engine/src/engine.cpp and the shared Motion modulators (hba/core/motion.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace st {

inline constexpr std::array<hba::core::ParamHelp, 25> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"knob{n}", "Turns the playing scene's control of the same number; 50% is where the scene itself sets it."},
    {"sens", "Raises or lowers the track's sound before Stage listens, without touching what you hear."},
    {"lowSplit", "Sets the frequency below which the Low source hears."},
    {"highSplit", "Sets the frequency above which the High source hears; Mid hears between the two."},
    {"rise", "Sets how fast Level, Low, Mid and High climb to a louder sound: the time to go 90% of the way."},
    {"fall", "Sets how fast Level, Low, Mid and High drop back: the time to go 90% of the way."},
    {"threshold", "Sets how sudden an attack must be before Onset fires; higher ignores softer hits."},
    {"onsetFall", "Sets how long Onset takes to fall 90% of the way after each hit."},
    {"motion", "Scales how far all four modulators move their destinations, from still to their full depth."},
    {"glide", "Sets how long the Key and Pitch sources take to slide 90% of the way to a new note."},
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

} // namespace st
