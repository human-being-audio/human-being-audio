// SPDX-License-Identifier: AGPL-3.0-or-later
// What each of Ligature's parameters does to the notes it sends, one sentence each (hba/core/param_help.h): the
// editor's hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is
// checked against core/src (perform.cpp, generate.cpp, song.cpp, document.cpp, compiled.cpp, theory.cpp),
// engine/src/engine.cpp, plugin/src/PluginProcessor.cpp and the shared lane timing (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace lg {

inline constexpr std::array<hba::core::ParamHelp, 53> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to by each route's amount, read as each note starts."},
    {"land", "Starts a launch on the next bar, or lands it on a 2- or 4-bar line, fitting in a bridge no longer than "
             "the line."},
    {"scene", "Launches section A, B, C or D through its bridge on the Land grid when automated while playing; the "
              "dash does nothing."},
    {"audition", "Plays the parts through a built-in sound on the audio output so you can hear them; the MIDI goes out "
                 "either way."},
    {"level", "Sets the built-in sound's level on the audio output, from silent to full; the MIDI is untouched."},
    {"beat", "Adds a kick and clap on each bar's first beat and a tick on the others, while the built-in "
             "sound is on."},
    {"keyChords", "Turns the white keys C4 to B5 into the section key's chord on each degree, its root on the bass "
                  "part."},
    {"voices", "Plays the built-in sound on one warm keys synth, or each part and the click on its own studio "
               "instrument."},
    {"role", "Leads and sends all four parts on their channels, or follows its group's leader and sends one part on "
             "channel 1."},
    {"linkGroup", "Picks which of four groups this instance joins: its followers play their part as the group's "
                  "leader plays it."},
    {"chordsVelocity",
     "Scales the chords' written velocities as they play: 0% silences them, 200% doubles them, never above 127."},
    {"bassVelocity",
     "Scales the bass line's written velocities as it plays: 0% silences it, 200% doubles them, never above 127."},
    {"melodyVelocity",
     "Scales the melody's written velocities as it plays: 0% silences it, 200% doubles them, never above 127."},
    {"arpVelocity",
     "Scales the arpeggio's written velocities as it plays: 0% silences it, 200% doubles them, never above 127."},
    {"chordsLength", "Scales how long each chord note is held as it plays, from 5% to three times as written."},
    {"bassLength",
     "Scales how long each bass note is held as it plays, from 5% to three times, never past the next note."},
    {"melodyLength",
     "Scales how long each melody note is held as it plays, from 5% to three times, never past the next note."},
    {"arpLength", "Scales how long each arpeggio note is held as it plays, from 5% to three times as written."},
    {"chordsOctave",
     "Shifts the chords by whole octaves as they play, two down to two up; a value between plays the nearest."},
    {"bassOctave",
     "Shifts the bass line by whole octaves as it plays, two down to two up; a value between plays the nearest."},
    {"melodyOctave",
     "Shifts the melody by whole octaves as it plays, two down to two up; a value between plays the nearest."},
    {"arpOctave",
     "Shifts the arpeggio by whole octaves as it plays, two down to two up; a value between plays the nearest."},
    {"strum", "Rolls each chord upward as it plays, its highest note up to 150 ms after its lowest; only the chords "
              "strum."},
    {"swing", "Delays every second 16th in all four parts as they play: 50% is straight, 67% a triplet shuffle, 75% "
              "the most."},
    {"motion{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"motion{n}Phase", "Starts each cycle further into the shape: 90° begins a quarter of the way in, 180° halfway."},
    {"motion{n}Swing", "Delays every second 16th of the shape: 50% plays straight, 75% the most."},
    {"motion{n}Depth", "Scales how far the modulator moves its routes, from not at all to its whole shape."},
    {"motion{n}Shape", "Picks the wave: sine, triangle, ramps, square, eight fixed random steps, a drawn curve, "
                       "drift or an ADSR curve."},
    {"motion{n}Mode",
     "Runs the cycle on the host's bars, or restarts it at the first beat of each pass of a section or bridge."},
    {"motion{n}Length", "Sets one cycle's length in note values, from 32 bars to a 1/32, before Feel and Speed."},
    {"motion{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"chordsStyle",
     "Picks the rhythm the chords are written in, from held chords through stabs and grooves to strums and comps."},
    {"bassStyle",
     "Picks the bass line's pattern, from a held root through offbeat, rolling and octave lines to walking ones."},
    {"melodyStyle", "Picks how the melody is written, from motifs and hooks to riffs and cascades, or turns it off."},
    {"arpStyle", "Picks the arpeggio's pattern, from straight 16ths and 8ths to rhythmic and harmonic figures, or "
                 "turns it off."},
    {"chordsDensity",
     "Writes more of the chords' optional hits and re-strikes as it rises, fewer as it falls; Energy moves it too."},
    {"bassDensity",
     "Writes more of the bass line's optional notes, fills and lifts as it rises, fewer as it falls; Energy moves it."},
    {"melodyDensity",
     "Writes a fuller melody as it rises and drops more of its notes as it falls; Energy moves it too."},
    {"arpDensity", "Writes more of the arpeggio's optional notes as it rises, fewer as it falls; Energy moves it too."},
    {"chordsRegister", "Writes the chords an octave lower or higher than Mid; Octave moves them further as they play."},
    {"bassRegister", "Writes the bass line an octave lower or higher than Mid; Octave moves it further as it plays."},
    {"melodyRegister", "Writes the melody an octave lower or higher than Mid; Octave moves it further as it plays."},
    {"arpRegister", "Writes the arpeggio an octave lower or higher than Mid; Octave moves it further as it plays."},
    {"chordsRate",
     "Writes the chords' rhythm at half or double speed against the bar; Hold, Push and Swell ignore it."},
    {"bassRate", "Writes the bass line's rhythm at half or double speed against the bar; Anchor and Halftime ignore "
                 "it."},
    {"melodyRate", "Writes the melody's rhythm at half or double speed against the bar."},
    {"arpRate", "Writes the arpeggio's rhythm at half or double speed against the bar; Counter ignores it."},
    {"humanize", "Moves each written note up to 7% of a 16th early or late and its velocity up to 14 either way, the "
                 "same each time."},
    {"energy", "Thickens every part and plays it harder above 55%, thins and softens it below, and opens the chord "
               "voicings as it rises."},
    {"mood", "Writes the melody in a darker or brighter mode of the key; the middle keeps the key's scale, Pentatonic "
             "ignores it."},
    {"tempo", "Sets the tempo of the preview and of dragged MIDI while the host is stopped; when it plays, the host's "
              "tempo wins."},
    {"voiceLead", "Voices each chord nearest the one before so its notes move least; off, every chord stacks up from "
                  "its root."},
}};

} // namespace lg
