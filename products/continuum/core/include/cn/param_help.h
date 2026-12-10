// SPDX-License-Identifier: AGPL-3.0-or-later
// What each of Continuum's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against cn/dsp_law.h, engine/src/mover.h, engine/src/engine.cpp and the shared Motion modulators
// (hba/core/motion.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace cn {

inline constexpr std::array<hba::core::ParamHelp, 57> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"morph", "Moves each partial from its own pitch toward its target: at 0 nothing moves, at 100% every partial "
              "lands on a tone."},
    {"glide", "Sets how long a partial takes to travel 63% of the way to a new target, so it slides into the "
              "harmony; at 0 it jumps."},
    {"reach",
     "Sets how far, in semitones, a target tone pulls the partials near it; one with no tone within 3.5 Reaches "
     "stays put."},
    {"focus", "Sets how far a peak must stand above the spectrum around it, from 7 to 24 dB, to count as a partial and "
              "move."},
    {"shift", "Moves every partial up or down by up to two octaves after Morph, leaving what is not a partial in "
              "place."},
    {"stretch", "Spreads the partials' pitches away from the root, or draws them toward it, by up to half the "
                "distance again in octaves."},
    {"formant", "Keeps the input's spectral envelope as the partials move, so a voice keeps its vowels instead of "
                "following the pitch."},
    {"detune", "Plays the moved partials up to 50 cents sharp on the left and as many flat on the right."},
    {"target", "Chooses what the partials move toward: notes you pick or play, one note's harmonic series, or the "
               "sidechain's partials."},
    {"root", "Sets the key of a Notes target and the fundamental of a Harmonics target."},
    {"notes", "Picks the chord or scale whose notes, in every octave, the partials move toward."},
    {"octave", "Sets the octave of the Harmonics fundamental, from C1 (33 Hz) to C5 (523 Hz)."},
    {"odd", "Fades the even harmonics out of a Harmonics target, so the partials gather on the odd ones for a "
            "hollow colour."},
    {"follow",
     "Lets held MIDI notes set the target (for Harmonics, the lowest note); the last chord stays after you let "
     "go."},
    {"hold", "Freezes the partials and keeps them sounding, still moved by Morph and Shift, while the rest plays on "
             "live."},
    {"texture", "Sets how much of what is not a partial (noise, breath, the hits of drums) is kept, from none to "
                "all of it."},
    {"stack", "Also sings every partial at the target's tones the Voicing names: at 50% each voice is as loud as "
              "the partial, at 100% only the voices sound, and the level stays where it was."},
    {"voicing", "Chooses the voices, each on the target's tone nearest its interval from where the partial lands: "
                "Triad a third and a fifth up, Open a fifth and an octave, Seventh a third, fifth and seventh, Octaves "
                "one down and one up, Sus a fourth and a fifth, Wide an octave down, a fifth and a tenth up."},
    {"stackRegister", "Moves every voice an octave down or up."},
    {"spread", "Spreads the voices across the stereo field: the first to the left, the second to the right, the "
               "third in the middle."},
    {"bloom", "Sets how long a voice takes to rise 63% of the way from its partial to its tone; at 0 it is there "
              "at once."},
    {"strum", "Brings the voices in one after another, this far apart, from when a partial starts."},
    {"drift", "Lets each voice wander slowly around its tone by up to this many cents, each at its own rate."},
    {"shade", "Turns each voice down (negative) or up by this many dB for every octave it sits above its partial."},
    {"echo", "Sends the moved sound into the echo; turned down, the repeats already going ring out."},
    {"echoTime", "Sets the time between repeats in note values at the host's tempo, from one analysis window (about 85 "
                 "ms) to 4 s."},
    {"feedback", "Sets how much of each repeat comes round again, up to 90%."},
    {"resolve", "Moves each repeat further toward the target and fades its non-partial sound faster, so the echoes "
                "settle."},
    {"climb", "Shifts each repeat by this many semitones, so the echoes climb or fall."},
    {"echoTilt", "Darkens each repeat (negative) or thins it (positive) by this many dB from 100 Hz to 10 kHz; no "
                 "pass gets louder."},
    {"pingPong", "Bounces the repeats from left to right and back; at 0 they keep the input's stereo."},
    {"duck", "Turns the echoes down by up to 20 dB while the input plays, so they fill the gaps."},
    {"guard", "Leaves everything below Guard Below where it is, so the kick and bass stay put and the echoes keep "
              "out of the low end."},
    {"guardHz", "Sets the frequency below which Low Guard leaves the sound untouched."},
    {"tilt", "Darkens or brightens the wet sound around a 1 kHz pivot."},
    {"width", "Narrows the wet sound to mono at 0 or doubles its side at 200%."},
    {"mix", "Blends the input with the moved sound; at 0 the input passes unmoved, sample-aligned, before Output and "
            "the limiter."},
    {"outputGain", "Sets the level after the mix, before the limiter."},
    {"limit", "Turns on the true-peak limiter at the end, which holds the output under Ceiling."},
    {"ceiling", "Sets the highest true peak the limiter lets out."},
    {"motion", "Scales every Motion modulator's depth at once."},
    {"audition", "Plays a built-in loop (bass, break, pad or arp) in place of the input, so a preset can be heard "
                 "without a track."},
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
    {"mod{n}Swing",
     "Delays every second sixteenth in Sync and Retrig: 50% and below plays straight, 75% and up the most."},
}};

} // namespace cn
