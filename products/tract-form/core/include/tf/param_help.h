// SPDX-License-Identifier: AGPL-3.0-or-later
// What each of Tract Form's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against engine/src (engine.cpp, engine_control.cpp, voice.h, voice_core.h, harmonic.h, squash.h, limiter.h), the
// laws in core/include/tf (feel.h, filter_law.h, fold_law.h, sculpt_law.h, sub_law.h, tract_law.h, beat_lock.h,
// staging.h, engine/include/tf/voice_pitch.h) and the shared Motion modulators (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace tf {

inline constexpr std::array<hba::core::ParamHelp, 95> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"coupling", "Scales how deeply the master sine phase-modulates both voices, from none to their full PM amounts."},
    {"beat", "Scales the voices' and the stack's detune, so the reese beats faster; under Beat lock it picks the "
             "division."},
    {"reach",
     "Sets the filter's cutoff as a harmonic of the note, from the 2nd to the 256th, so it follows the pitch."},
    {"tract", "Blends in the five-formant vowel filter, from dry at 0 to the vowel filter alone at 100%."},
    {"warp", "Mixes the folder's output against the unfolded voices, from dry at 0 to fully folded at 100%."},
    {"sculpt",
     "Puts the first Sculpt band, or the comb's pitch, on this harmonic of the note, from the 1.5th to the 48th."},
    {"motion", "Scales how far all six modulators move their destinations, from still to their full depth."},
    {"width",
     "Pans A left and B right (mono at 0, 18% bleed at 100%) and spreads Tract formants, Phaser, Comb, Disperse and "
     "FreqShift."},
    {"glide",
     "Sets how long pitch slides to a new note along Glide curve; Portamento chooses which notes glide."},
    {"phaseReset", "Restarts every oscillator at the same fixed phases on each untied note, after a 1 ms fade if a "
                   "note is sounding."},
    {"beatLock",
     "Sets the voices a fixed number of Hz apart, so they beat once per division of the host's tempo that Beat picks."},
    {"punchAmt",
     "Starts each untied note up to 24 semitones sharp and drops it to pitch over Punch time; soft notes start lower."},
    {"punchMs", "Sets how long Punch takes to fall to 1% of its start, from 5 to 180 ms."},
    {"aDetune",
     "Detunes voice A by up to 50 cents at full Beat (Beat scales it); under Beat lock it sets A's share of the beat."},
    {"bDetune",
     "Detunes voice B by up to 50 cents at full Beat (Beat scales it); under Beat lock it sets B's share of the beat."},
    {"aRatio", "Sets voice A's frequency as a multiple of the note's, from ×0.25 to ×8; whole numbers stay harmonic."},
    {"bRatio", "Sets voice B's frequency as a multiple of the note's, from ×0.25 to ×8; whole numbers stay harmonic."},
    {"aPhase", "Offsets voice A's phase from the master's by up to a full cycle, setting where A and B start their "
               "beating."},
    {"bPhase", "Offsets voice B's phase from the master's by up to a full cycle, setting where A and B start their "
               "beating."},
    {"aPm", "Sets how deeply the master sine phase-modulates voice A, up to 8 radians at full Coupling; below zero, "
            "inverted."},
    {"bPm", "Sets how deeply the master sine phase-modulates voice B, up to 8 radians at full Coupling; below zero, "
            "inverted."},
    {"aModel",
     "Picks voice A's oscillator: Sine, Saw, Pulse, phase distortion, seven-saw Hyper, or formant-shaping FM."},
    {"bModel",
     "Picks voice B's oscillator: Sine, Saw, Pulse, phase distortion, seven-saw Hyper, or formant-shaping FM."},
    {"aShape",
     "Shapes voice A: warps Sine, bends Saw, narrows Pulse, shifts PD, detunes Hyper, or sweeps formant skirt."},
    {"bShape",
     "Shapes voice B: warps Sine, bends Saw, narrows Pulse, shifts PD, detunes Hyper, or sweeps formant skirt."},
    {"stack", "Plays 1 to 7 copies of each voice, detuned around it by Spread, at equal power so the level holds."},
    {"spread",
     "Detunes the stack's outer copies up to 60 cents at full Beat, growing with its square; under Beat lock, in Hz."},
    {"fbTime",
     "Sets the feedback loop's delay in cycles of the note, from a quarter to four, so the loop follows the pitch."},
    {"fbAmount", "Feeds the voices' undetuned sines back into their phase through the delay, up to 2π radians: "
                 "rougher, then chaotic."},
    {"vowelA", "Picks the vowel the Tract's formants sit on at Morph 0."},
    {"vowelB", "Picks the vowel the Tract's formants sit on at Morph 100%."},
    {"morph",
     "Moves formants from Vowel A to Vowel B, or scrubs the active FSeq trajectory from start to end."},
    {"tractShift",
     "Moves all five formants up or down by up to two octaves, keeping their Q, while the note stays put."},
    {"tractQ", "Sets the formants' width: 2.4 times natural at 0, natural at 50%, 0.42 times natural at 100%."},
    {"tractPos", "Puts the Tract before the fold, which then folds the vowel, or after it, to voice the fold's "
                 "harmonics."},
    {"foldType",
     "Picks the folder's curve, from folds and wraps to clippers, tubes and a rectifier; a change crossfades over "
     "10 ms."},
    {"drive", "Pushes the voices into the folder by up to 30 dB, so the wave folds over more and gains harmonics."},
    {"asym", "Offsets the signal into the folder by up to half of full scale, folding one side more for even "
             "harmonics."},
    {"weight",
     "Darkens the growl above its 3rd harmonic or higher, toward 12 dB/oct far above, holding the octave there level."},
    {"filterType",
     "Picks Filter 1 across 16 models: Clean, Ladder, Sallen-Key, Post-P1, LP/BP/HP, Notch, Peak, Vowel, Stagger and "
     "Combs."},
    {"filterRes",
     "Sharpens the cutoff's peak or narrows the notch (not Clean); ladders and Sallen-Key ring by themselves near the "
     "top."},
    {"filterDrive",
     "Pushes up to 24 dB more into the filter, louder and saturating harder; the Clean type ignores it."},
    {"filterPos", "Puts the filter before the Tract and fold, a clean low-pass at four times Reach then taming the "
                  "fold, or after."},
    {"sculptDepth",
     "Cuts up to 30 dB or lifts up to 15 dB in Bell; sets mix/polarity in Phaser and Comb, or spread/chirp in "
     "Disperse."},
    {"sculptCount", "Sets how many bands Bell, Phaser and Disperse play, from 1 to 6; Comb ignores it."},
    {"sculptSpread",
     "Sets each band's harmonic ratio (×1.2 to ×4) in Bell, Phaser and positive-depth Disperse."},
    {"sculptRes",
     "Narrows bands from Q 1.5 to 24, raises Phaser/Comb feedback, and sharpens Disperse group-delay peaks."},
    {"sculptMode",
     "Chooses peaks and dips on the harmonics, fed-back all-pass notches, a tuned comb, or an all-pass phase "
     "disperser."},
    {"midGain", "Sets the growl's mid level by ±12 dB before its clipper, so a boost also drives the clip harder."},
    {"sideGain", "Sets the growl's side level by ±12 dB before its clipper; the side is cut below the crossover."},
    {"xover", "Sets the frequency, 60 to 300 Hz, below which the growl's side is cut, so its lows play in mono."},
    {"subSplit",
     "Sets where the sub hands over to the growl, as a harmonic of the note from 1.5 to 6, held within 30 to 400 Hz."},
    {"fit", "Turns the sub's phase through a full cycle; at 0° its fundamental leaves in phase with the master sine."},
    {"subWarmth",
     "Adds the sub's 2nd and 3rd harmonics, phase-locked, before its low-pass; low settings stay near a pure sine."},
    {"subLevel", "Sets the sub's level, silent to full; with Limit on, a loud sub makes the growl's limiter turn the "
                 "growl down to fit."},
    {"growlLevel",
     "Sets the growl's level after its clipper and limiter, from silent to full; the sub stays as it is."},
    {"squash", "Compresses the growl in three bands, down above one threshold and up below another, never quieter."},
    {"ampAttack", "Sets how long a note takes to rise to full level, from 1 to 500 ms, rising fastest at the start."},
    {"ampDecay", "Sets how long the level takes to fall 99% of the way from full to Sustain after the attack."},
    {"ampSustain", "Sets the level a held note settles at after the decay, from silent to full."},
    {"ampRelease", "Sets how long the level takes to fall to silence after the note ends, from 5 ms to 2 s."},
    {"ampVelocity", "Sets how much quieter soft notes play: at 0 every note is full, at 100% level follows velocity."},
    {"limit", "Holds the growl and sub under full scale with look-ahead limiters; off, only a soft clip from +6 dBFS "
              "remains."},
    {"ceiling", "Turns the output down by up to 12 dB at the very end, so with Limit on its peaks stay under it."},
    {"quality", "Runs the voices, tract and filters at 2, 4 or 8 times the host rate: higher aliases less, costs more "
                "CPU."},
    {"mod{n}On", "Starts or stops the modulator; stopped, it sends nothing to its routes."},
    {"mod{n}Rate",
     "Sets one cycle's length in note values, from 32 bars to a 1/32, in every mode but Free and Free R."},
    {"mod{n}Phase", "Sets where in its cycle the modulator starts, from 0 to 360°."},
    {"mod{n}Depth",
     "Sets how far the modulator moves its routes, before Motion scales it; below zero it plays its shape upside "
     "down."},
    {"mod{n}Shape", "Picks the modulator's wave: classic shapes, random steps, a drawn curve, a smooth random drift or "
                    "an ADSR."},
    {"mod{n}Follow", "Plays another modulator's shape and rate, at Ratio, in place of this one's own."},
    {"mod{n}Ratio",
     "Sets how fast a following modulator runs against the one it follows, from a quarter to four times."},
    {"mod{n}Mode", "Chooses its clock: host bars, tempo from each note, one pass per note as an envelope, or Hz, free "
                   "or from each note."},
    {"mod{n}Hz", "Sets the cycles per second in Free and Free R, from 0.01 to 20."},
    {"mod{n}Sustain", "Sets where an Envelope-mode shape holds while the note is held; at 100% it plays once."},
    {"mod{n}Loop", "Repeats an Envelope-mode shape from its start to its sustain point while the note is held."},
    {"mod{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"mod{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"mod{n}Swing", "Delays every second sixteenth in Sync and Retrig: 50% plays straight, 75% the most."},
    {"playMode", "Legato ties a note played over a held one; Mono restarts the envelope, Punch and note clocks on "
                 "every note."},
    {"glideMode", "Always slides into every new note; Legato slides only into tied notes and back to a key still "
                  "held."},
    {"bendRange", "Sets how far the pitch wheel bends the note each way, from 2 to 48 semitones."},
    {"octave", "Transposes every note, from two octaves down to one up."},
    {"reeseCross",
     "Blends voice A and B together before Tract, Fold and Filters so they intermodulate like a true summed Reese."},
    {"crossFm",
     "Phase-modulates voices A and B into each other above zero, or blends ring modulation between them below zero."},
    {"unvoiced",
     "Injects formant-tracked stereo breath and fricative noise from the Tract or FSeq into the voices before folding."},
    {"tractMode",
     "Runs the Tract between two vowels or scrubs one of seven formant-sequence (FSeq) trajectories with Morph."},
    {"filterRouting",
     "Routes Filter 1 and Filter 2 in Serial, Parallel, Inter-Fold (with second-stage tube grit) or crossover Split."},
    {"filter2Type",
     "Picks the second filter: LP 12/24, HP 12, BP 12/24, Notch, Peak, Allpass, Ladder, Sallen-Key, Vowel, Comb or "
     "FreqShift."},
    {"filter2Cutoff",
     "Sets Filter 2's cutoff as a harmonic of the note, from the 2nd to the 256th, tracking the pitch."},
    {"filter2Res", "Sets Filter 2's resonance, focus or feedback, from gentle shaping up to self-oscillation."},
    {"filterMix",
     "Blends Filter 2 wet in Serial and Inter-Fold, balances Filter 1 and 2 in Parallel, or sets the Split crossover."},
    {"air",
     "Lifts the growl's upper presence with a pitch-tracked Butterworth high-shelf up to +9 dB above 2.2 to 5.2 kHz."},
    {"glideCurve",
     "Bends the portamento pitch curve from a snappy exponential dive below zero to an expressive S-curve above zero."},
}};

} // namespace tf
