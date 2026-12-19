// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Valence's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against engine/src (engine.cpp, shapers.h, fx.h, adsr.h), vl/envelope.h, vl/filters.h, vl/mix_law.h, the shared
// filter models (hba/dsp/filter.h), Character stage (hba/dsp/character.h) and lane time (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace vl {

inline constexpr std::array<hba::core::ParamHelp, 69> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"cutoff1",
     "Sets Filter 1's cutoff, or its vowel, comb pitch or shift; key tracking, Filt Env and routes move it from here."},
    {"cutoff2", "Sets Filter 2's cutoff; with Link Cutoffs on it sets the interval to Filter 1's, unity at 2.4 kHz."},
    {"res{n}", "Sharpens the filter's peak at its cutoff (a Vowel's focus), feeds back combs and the shifter, steepens "
               "VariSlope."},
    {"drive",
     "Pushes each voice harder into the Saturation shape, the level held roughly steady; at 0 it is bypassed."},
    {"filterBalance",
     "Crossfades from Filter 1's output to Filter 2's, half of each at the centre; Serial 6 always plays Filter 2."},
    {"hyperDetune", "Detunes the stack's saws or pulses and the Unison voices apart, shortens Grain's grains, detunes "
                    "TZFM's right side."},
    {"hyperDensity",
     "Sets how many saws or pulses a Saw or Pulse Stack plays, 1 to 9, fading the last one in; Osc 2 stops at 5."},
    {"wtMorph", "Scans the wavetable's frames, crossfades Classic VA's two waves, sets TZFM's ratio and spreads Pulse "
                "Stack's widths."},
    {"osc{n}Mode",
     "Picks the engine: saw or pulse stacks, analog waves, or a wavetable read plain, as PWM, formant, grains or FM."},
    {"osc{n}Wave", "Picks the wavetable the oscillator reads, or your own audio file; Classic VA takes a wave pair, "
                   "stacks ignore it."},
    {"hyperSpread", "Widens the oscillators: pans the stack's voices and the Unison voices apart, and splits Formant, "
                    "Grain and TZFM."},
    {"osc1Shape", "Sets pulse width, blends Saw Stack toward a pulse, moves Formant and Grain's formant, sets TZFM's "
                  "depth; both oscs."},
    {"subLevel",
     "Sets the level of a sub an octave below Osc 1; Sub Shape decides whether it goes through the filters."},
    {"subShape", "Picks the sub's wave; Direct ones skip the filters and effects in mono, and Direct Punch drops each "
                 "note from 18 st up."},
    {"noiseLevel", "Mixes white noise, different in each channel, into the filters with the oscillators."},
    {"osc2Semi", "Tunes Osc 2 against Osc 1 in semitones, up to two octaves either way."},
    {"osc2Fine", "Detunes Osc 2 from Osc 1 by up to half a semitone either way, so the two beat against each other."},
    {"oscBalance", "Crossfades Osc 1 into Osc 2 at equal power: the centre plays each at 71% of its full level."},
    {"syncAmount",
     "Restarts Osc 2 on every cycle of Osc 1 and raises its pitch up to two octaves, sweeping the sync tone."},
    {"fmAmount", "Phase-modulates Osc 2 with Osc 1, adding brighter, clangorous sidebands as it rises."},
    {"ringMod", "Adds Osc 1 times Osc 2 to the mix: a ring-modulated tone at their sum and difference frequencies."},
    {"filt1Type",
     "Picks which of the studio's filter models Filter 1 plays, from clean and ladder low-passes to combs."},
    {"filt2Type",
     "Picks which of the studio's filter models Filter 2 plays, or Bypass, which passes its input untouched."},
    {"filterRouting", "Chains Filter 1 into 2 (Serial 6 adds a resonant 12 dB low-pass between), or runs them on the "
                      "mix or one osc each."},
    {"cutoffLink",
     "Makes Filter 2 follow Filter 1's moving cutoff at the interval Cutoff 2 sets; its matrix routes still add."},
    {"keyTrack", "Moves both cutoffs with the note played, at 100% an octave per octave away from middle C."},
    {"satType", "Picks the shape Drive pushes the voices into: gentle asymmetric curves, folds, wraps, bit and rate "
                "crushers, fuzzes."},
    {"satPost",
     "Moves the saturation from after Filter 1 to after Filter 2, or after the two are mixed in Parallel and Split."},
    {"ladderPreSat", "Adds a soft clip after a Ladder filter's first pole and eases the one at its input; other filter "
                     "types ignore it."},
    {"vintageAir", "Colours all the voices before the effects: an air shelf, sub boost, phase smear, grit, bass "
                   "harmonics, width or a cab."},
    {"filtEnvAmt", "Sets how far and which way Env F sweeps the cutoffs: at full, 5.2 octaves (3.9 on an unlinked "
                   "Filter 2), less when soft."},
    {"ampAttack", "Sets how long each note takes to rise from silence to full level."},
    {"ampDecay", "Sets how long the level takes to fall from full to the sustain level, 60 dB of the way there."},
    {"ampSustain", "Sets the level a held note stays at after the decay, as a share of its peak."},
    {"ampRelease", "Sets how long a note takes to fade 60 dB once its key, and the sustain pedal, let go."},
    {"filtAttack", "Sets how long the filter envelope takes to rise from zero to full at the start of each note."},
    {"filtDecay", "Sets how long the filter envelope takes to fall from full to its sustain, 60 dB of the way there."},
    {"filtSustain", "Sets where the filter envelope holds while the key is down, as a share of its peak."},
    {"filtRelease",
     "Sets how long the filter envelope takes to fall 60 dB once the key, and the sustain pedal, let go."},
    {"lfo{n}Shape", "Picks the LFO's wave: sine, triangle, ramps, square, eight fixed steps, a drawn curve, a smooth "
                    "random drift or ADSR."},
    {"lfo{n}Mode", "Chooses its clock: the host's timeline, a restart on each new note, a one-shot envelope, or Hz, "
                   "free or restarted."},
    {"lfo{n}Length",
     "Sets one cycle's length in note values, from 32 bars to a 1/32, in Sync, Retrig and Envelope modes."},
    {"lfo{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"lfo{n}Rate", "Sets the cycles per second in Free and Free R, from 0.05 to 20, before Speed."},
    {"lfo{n}Speed", "Reads the cycle faster or slower in musical steps, from a quarter to four times, in every mode."},
    {"lfo{n}Phase", "Starts the cycle further into the shape: 90° begins a quarter of the way in, 180° halfway."},
    {"lfo{n}Swing", "Delays every second 16th of the shape in Sync and Retrig: 50% plays straight, 75% the most."},
    {"lfo{n}Sustain",
     "Sets where in its cycle an Envelope-mode LFO holds while the note is held; at 100% it plays through once."},
    {"lfo{n}Loop", "Repeats an Envelope-mode LFO from its start to its sustain point while the note is held."},
    {"lfo1Dest", "Picks what LFO 1 moves at its Depth; Filter FM lets Osc 1 sweep Filter 1, and the Env choices send "
                 "Env F instead."},
    {"lfo2Dest", "Picks what LFO 2 moves at its Depth; Filter FM lets Osc 1 sweep Filter 1, and the Env choices send "
                 "Env F instead."},
    {"lfo{n}Amt", "Sets how far and which way the LFO moves its Dest, or how much of an Env choice it sends; matrix "
                  "routes ignore it."},
    {"phaserMix",
     "Mixes in a stereo phaser sweeping 200 Hz to 3.6 kHz, its sides a quarter cycle apart; at full it is half wet."},
    {"phaserRate", "Sets how many times a second the phaser sweeps, from 0.05 to 6."},
    {"chorusMix", "Mixes in a stereo chorus: two slowly moving delays a side, 6 to 18 ms, crossed between the sides."},
    {"delayMix",
     "Adds ping-pong echoes over the dry sound, each repeat darker and softly saturated; feedback is fixed."},
    {"delayTime",
     "Sets the left echo's time; the right repeats at three quarters of it, both drifting slightly like tape."},
    {"reverbMix", "Mixes in a reverb after the delay, the last effect before the mono sub and the output level."},
    {"reverbDecay", "Sets how long the reverb's tail takes to fall 60 dB at 1 kHz, from 0.2 to 8 seconds."},
    {"playMode", "Plays 16 voices, one (Legato without retriggers, Punch with a filter and level kick), or 2 or 4 "
                 "detuned per note."},
    {"glide",
     "Slides each new note's pitch from the last note's over this time, in every voice mode; Off starts in tune."},
    {"bendRange", "Sets how far the pitch wheel bends every note up or down, from 2 to 24 semitones."},
    {"octave", "Shifts every note up or down by up to two octaves, the sub and key-tracked cutoffs with it."},
    {"quality", "Runs every voice, its filters and saturation at 1, 2 or 4 times the host rate: higher aliases less, "
                "costs more CPU."},
    {"outputGain",
     "Sets the level after the effects and mono sub, before the limiter that holds peaks under -0.3 dBFS."},
    {"monoSubHz",
     "Sums everything below this frequency to mono with a 24 dB/oct crossover; Off leaves the lows stereo."},
    {"touchPlay",
     "Sounds the audition chord when you press or drag the spectral bench; off by default so tweaks play no note."},
    {"refPitch", "Sets the A4 concert reference pitch in hertz (415 to 466 Hz, default 440 Hz)."},
}};

} // namespace vl
