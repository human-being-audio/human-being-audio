// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Strike Body's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against engine/src (engine.cpp, voice.cpp), sb/performance.h, sb/formulas.h, sb/modal_models.h, sb/modulation.h,
// engine/include/sb/micro_room.h and the shared lane timing the LFO plays (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace sb {

inline constexpr std::array<hba::core::ParamHelp, 71> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"punch",
     "Deepens and quickens the pitch drop and adds body FM, tension, click, wire duck, scoop and drive together."},
    {"tight", "Shortens the body, shell and wire decays to 0.41 times at +100%, lengthens them 2.45 times at -100%."},
    {"metal", "Tunes the shell up to 3.5 st higher, stretched, brighter, longer and louder, and turns the body down."},
    {"smack", "Adds up to 55% Disperser, 25% Scoop and 42% Drive on the whole hit, for a harder front."},
    {"force", "Sets how hard a hit plays: every layer from a quarter to full level, and the shell's tension bend."},
    {"bodyHz", "Tunes the body's resting pitch, which the drop falls to; the shell is tuned from it by Shell Tune."},
    {"bodyWave", "Picks the body's wave: a sine, one with soft 2nd and 3rd harmonics, one with odd harmonics, or one "
                 "clipped near square."},
    {"bodyPhase", "Sets where the body's wave starts its cycle: 0° rises from zero, 90° starts at its peak behind a "
                  "0.2 ms fade-in."},
    {"pitchDrop", "Starts the body up to 36 semitones above its pitch and sweeps it down over Drop Time."},
    {"pitchCurve",
     "Shapes the drop: 50% falls exponentially, lower holds the pitch up and falls late, higher snaps down."},
    {"pitchTime", "Sets how long the drop takes to fall to a thousandth of its depth; Punch shortens it by up to 35%."},
    {"bodyDecay", "Sets the time the body's level takes to fall 60 dB, before Tight and the articulation scale it."},
    {"bodyFm",
     "Phase-modulates the body by a sine at FM Ratio times its pitch, strongest at the front of the drop, for grit."},
    {"bodyFmRatio",
     "Sets the FM modulator's pitch as a multiple of the body's: whole numbers stay harmonic, others clang."},
    {"bodyLevel", "Sets the body layer's level, before Force and the articulation scale it."},
    {"shellModel", "Picks the 24 modes' tuning and weights: a snare head and shell, a steel plate, a membrane, a bar, "
                   "a pipe or a bell."},
    {"malletType",
     "Picks what strikes the shell: a stick, felt, a metal tap, two hits 2.2 ms apart, a thump or a chirp."},
    {"shellTune", "Tunes the shell's lowest mode in semitones from Body Hz, so the shell follows the body's pitch."},
    {"shellTension", "Bends the shell's modes sharp at the strike, the lowest up to 22% at full force, easing back "
                     "over a 16 ms time constant."},
    {"strikePos", "Moves the strike from the centre, which favours the low round modes, toward the rim, which brings "
                  "out higher ones."},
    {"shellStretch",
     "Spreads the shell's overtones higher above its lowest mode, or squeezes them toward it below zero."},
    {"shellDecay",
     "Sets the time the shell's lowest mode takes to fall 60 dB; higher modes end sooner, more so as Hi Damp rises."},
    {"shellDamp",
     "Makes the shell's higher modes die away faster still than its lowest, for a darker ring as it fades."},
    {"shellSpread",
     "Pans the shell's modes alternately left and right, keeping the lowest mode and one other in the centre."},
    {"shellOffsetMs",
     "Moves the shell up to 5 ms earlier or later than the body; earlier is done by delaying the other layers."},
    {"shellInvert", "Flips the shell layer's polarity, which changes how it sums with the body in the lows."},
    {"shellLevel", "Sets the shell layer's level, before Force and the articulation scale it."},
    {"wireColor", "Picks the wire's noise: a snare rattle band, a gritty stepped version of it, or an airy high hiss."},
    {"wireBuzz", "Makes the wire's level follow the shell and body as they swing, so it rattles with them."},
    {"clickAmt", "Sets the click's level: a 0.1 ms pulse then noise fading with a 2.2 ms time constant, mostly "
                 "band-passed at Click Tone."},
    {"clickTone", "Tunes the click's band-pass (Q 1.4): low for a knock, high for a tick."},
    {"wireDuck",
     "Holds the wire back at the strike, silent at 100%, so the body and shell land first and the rattle swells in."},
    {"wireDuckMs", "Sets how long the wire takes to come back from the duck to within 0.1% of its full level."},
    {"wireTone",
     "Tunes the wire's noise band and a parallel high-pass at 0.35 times it: lower is darker, higher fizzier."},
    {"wireDecay", "Sets the time the wire takes to fall 60 dB, before Tight and the articulation scale it."},
    {"wireWidth",
     "Spreads the wire from mono to wide by giving the right channel its own noise in place of the left's."},
    {"wireOffsetMs",
     "Moves the wire and click up to 5 ms earlier or later than the body; earlier is done by delaying the others."},
    {"wireInvert", "Flips the polarity of the wire and the click, which changes how they sum with the other layers."},
    {"wireLevel", "Sets the wire noise's level, before Force and the articulation scale it; the click has its own."},
    {"humanize",
     "Varies each hit: its pitch by up to 0.35 semitones, its decays by up to 14% and its strike position by 10%."},
    {"disperserAmt", "Smears the hit's phase through up to eight all-pass pairs, stretching the attack without "
                     "changing its frequency balance."},
    {"disperserHz", "Sets where the disperser's all-passes turn: below it the hit is delayed most, so the lows trail."},
    {"drive", "Saturates the whole hit through the chosen shaper, up to 8.5 times the gain into it."},
    {"driveModel", "Picks the drive's curve: a clip, a tube, two folds, a sine, a parabola, two asymmetric, a wrap, a "
                   "rectifier, a bounce."},
    {"scoopAmt",
     "Above zero cuts 380 Hz by up to 5.5 dB and lifts above 6.2 kHz; below zero lifts 380 Hz and dulls the top."},
    {"roomAmt", "Adds a small room of 8 to 32 ms reflections, high-passed at 220 Hz, louder and longer as it rises."},
    {"subMono", "Sums everything below 120 Hz to mono after the drive, so the low end stays centred."},
    {"limiter",
     "Holds true peaks under -0.35 dBFS with a look-ahead limiter; off, a soft clip holds samples under +1.9 dBFS."},
    {"outputDb", "Sets the level of everything that leaves, from -18 to +6 dB, before the limiter."},
    {"env{n}Time",
     "Sets how long the envelope's drawn curve takes to play from each hit; then it holds its last point."},
    {"lfoShape", "Picks the LFO's wave: classic shapes, a fixed pattern of eight random steps, a drawn curve, or a "
                 "smooth random drift."},
    {"lfoMode",
     "Clocks the LFO to the host's timeline, to each hit at the tempo, or in Hz, free or restarted by each hit."},
    {"lfoRate", "Sets one LFO cycle's length in note values, from 8 bars to a 1/32, in Sync and Retrig."},
    {"lfoHz", "Sets the LFO's cycles per second in Free and Free R, from 0.05 to 20."},
    {"lfoPhase", "Sets where in its cycle the LFO starts."},
    {"keyTrack",
     "Kit plays Ghost, Rim and Roll on C#, D and D#/E; Chromatic plays every note as a Main hit pitched from note 60."},
    {"ghostBelow", "In Kit mode, plays a Main hit softer than this velocity as a Ghost; 0% never does."},
    {"chokeMode",
     "Split Sub fades earlier hits' body on each new hit, Poly 4 lets four hits ring, Mono cuts them all."},
    {"quality", "Oversamples the drive 2, 4 or 8 times: higher aliases less and costs more CPU."},
    {"bypass", "Silences the output; a hit already sounding holds and carries on when it is off."},
    {"bodyMute", "Silences the body layer, unless Layer Solo picks a layer."},
    {"shellMute", "Silences the shell layer, unless Layer Solo picks a layer."},
    {"wireMute", "Silences the wire and the click, unless Layer Solo picks a layer."},
    {"layerSolo", "Plays only the body, the shell, or the wire and click, whatever the mutes say."},
    {"dynamics",
     "Scales the hit after Drive and Limiter independently of Force, with 6 dB per velocity halving at 100%."},
    {"attackWidth",
     "Starts the wire at this width and the shell at this fraction of Spread when Width Time is above zero."},
    {"widthTime", "Sets the time to reach Wire Width and shell Spread, with zero applying both from the start."},
    {"clapHands", "Excites the wire with two to four strikes, starting Wire Decay on the last one."},
    {"clapGap", "Sets the average time between strikes of the clap."},
    {"clapTexture", "Moves from short, evenly spaced contacts to softer, longer bursts with looser timing."},
}};

} // namespace sb
