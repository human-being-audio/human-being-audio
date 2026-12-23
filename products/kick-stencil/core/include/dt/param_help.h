// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Kick Stencil's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against kick.h, shaper.h, modulators.h, pattern.h, engine/src/engine.cpp and body_shaper.h.
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace dt {

inline constexpr std::array<hba::core::ParamHelp, 67> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"tuneHz",
     "Sets the pitch the sweep falls to, 28 to 120 Hz, moved by the kit slot's offset and, in Chromatic, the MIDI "
     "note."},
    {"punchAmt", "Scales how far above Tune the pitch drop starts, from 0.55 to 1.2 times Pitch depth's range."},
    {"lengthMs",
     "Sets how long the hit lasts before Tight, the slot and Zero-X; the pitch and level curves stretch to it."},
    {"clickAmt", "Sets the level of each hit's impact layer: beater, FM knock, noise and sample, scaled by the slot's "
                 "click and Force."},
    {"drive", "Pushes the body, and Glue's share of the sub, up to 7.5 times harder into the shaper, with the level "
              "made up after."},
    {"tight", "Shortens the hit by up to 42% and deepens the box cut by up to 2.5 dB."},
    {"force", "How hard the kick is struck: scales the pitch drop, the impact layer and Twin-T's strike, not the sub "
              "or body level."},
    {"coreTopology", "Picks the oscillator: a pure sine, a struck resonator that saturates, a sine with five "
                     "harmonics, or drum modes."},
    {"startPhase", "Sets where in its cycle the oscillator starts; off a zero crossing, a 0.15 ms fade-in keeps the "
                   "start from clicking."},
    {"harm{n}", "In the Harmonic core, sets this partial's level against the fundamental; Tilt makes the higher ones "
                "fade faster."},
    {"harmTilt",
     "In the Harmonic core, makes each partial die away faster the higher it is; at 0% they fade together."},
    {"tension", "Bends the pitch up while the hit is loud, most on Membrane, stretching and lifting its overtones; "
                "drives Twin-T harder."},
    {"cavityHz", "Sets the pitch of the cavity resonance added to the body, from 45 to 180 Hz."},
    {"cavityQ",
     "Adds a resonant cavity to the body on every core: higher rings narrower, longer and louder; off below 1%."},
    {"pitchDepth",
     "Sets the pitch drop's range, 2.2 to 7.8 octaves over the drawn curve's full height, before Punch and Force."},
    {"beaterType", "Picks what strikes the head: felt, wood, plastic, leather with noise, metal partials, or one sine "
                   "cycle (Dirac)."},
    {"beaterHard",
     "Makes the beater ring shorter and sharper; it also raises Felt's pitch and narrows Dirac's one cycle."},
    {"beaterTone", "Sets the beater's low-pass (Q 0.75) from 250 Hz to 16 kHz: lower is duller."},
    {"fmDepth",
     "Sets the FM knock's level and brightness: a two-operator tone that falls from 5 to 1.8 times the pitch."},
    {"fmRatio",
     "Sets the FM knock's modulator at 0.5 to 8 times its carrier; ratios off whole numbers sound more metallic."},
    {"fmDecayMs", "Sets how long the FM knock takes to fall 60 dB, and so how fast its carrier sweeps down."},
    {"noiseMode", "Filters the noise layer as a low-pass, a band-pass or a high-pass at Noise tone."},
    {"noiseLevel", "Sets the level of the filtered noise within the impact layer."},
    {"noiseHz", "Sets the noise filter's frequency from 400 Hz to 16 kHz: the corner in LP and HP, the centre in BP."},
    {"noiseQ", "Sharpens the noise filter's resonance, Q 0.65 to 5.15, for a narrower, more pitched band."},
    {"noiseDecayMs", "Sets how long the noise takes to fall 60 dB, from 10 ms to 1 s, unless the hit ends first."},
    {"clickWavMix", "Mixes your loaded click sample into the impact layer, for the first 140 ms of each hit."},
    {"subLevel",
     "Sets the sub band's level, up to 125%: the fundamental, kept out of the shaper but for Glue's share."},
    {"bodyLevel",
     "Sets the body band's level into the shaper, up to 125%: the partials, the sweep's top and the cavity."},
    {"clickLevel", "Sets the impact layer's level on the output, up to 125%, after each hit's own Click."},
    {"envAttack", "Raises or lowers the sub and body over the hit's first few milliseconds, by up to 6.5 dB."},
    {"envPunch", "Raises or lowers the sub and body around 24 ms into the hit, by up to 5.5 dB."},
    {"envTail", "Raises or lowers the sub and body from about 58 ms into the hit to its end, by up to 7 dB."},
    {"shaperType",
     "Picks the curve Drive pushes the body into, from smooth tube or tape saturation to clipping and folding."},
    {"shaperGlue", "Sends this share of the sub through the shaper with the body, so the two saturate together."},
    {"boxCutHz", "Sets the centre of the box cut, from 180 to 520 Hz: the boxy band the sweep passes through."},
    {"boxCutDb", "Turns the body down around Box tune by up to 18 dB; Tight adds up to 2.5 dB more."},
    {"boxZeroPhase", "Cuts each partial by where its frequency sits, with no phase shift; off, a minimum-phase bell "
                     "filter cuts the body."},
    {"airWidth", "Spreads the noise layer in stereo by giving the right channel noise of its own; at 0% it is mono."},
    {"phaseRotate", "Shifts the whole kick's phase by this angle against an all-pass reference, to sit it with the "
                    "bass; 0° bypasses."},
    {"disperseAmt", "Mixes in eight all-passes that delay most below Disperser tune, smearing the attack; below 100% "
                    "the mix dips some bands."},
    {"disperseHz",
     "Sets where the disperser's all-passes turn, from 90 Hz to 1.2 kHz: below it the kick is delayed most."},
    {"outputDb", "Sets the level from -18 to +6 dB before the ceiling."},
    {"ceilingDb",
     "With Limit on, sets the highest sample peak let out; the soft clip begins at 85% of it and adds no latency."},
    {"limitOn",
     "Soft-clips sample peaks at the ceiling with no look-ahead; off, only a safety clip up to +1.2 dBFS stays."},
    {"humanize",
     "Varies each hit's pitch by up to 0.4% and its length by up to 3% either way, and gives it its own noise."},
    {"activeSlot",
     "Picks the kit slot Chromatic mode plays; in Kit mode, MIDI notes 36 to 39 pick slots A to D instead."},
    {"slotMorph", "Blends the slot's tune, length, click, drive and level toward the next slot's (D toward A)."},
    {"seqRun", "Plays the step pattern, on the host's beat while it plays and on its own clock while it is stopped."},
    {"seqSteps", "Sets how many steps the pattern loops: 16 or 32."},
    {"seqRate", "Sets each step's length: a sixteenth, a sixteenth triplet or a thirty-second."},
    {"seqSwing", "Delays every second step by up to half a step."},
    {"keyTrack", "Kit plays slots A to D on notes 36 to 39; in Chromatic, MIDI notes alone transpose the chosen slot "
                 "from note 36."},
    {"chokeMode",
     "Mono cuts the last hit in 1.2 ms when the next starts, Split Sub fades only its sub, Poly 4 lets four ring."},
    {"zeroCross", "Moves the hit's end by up to 15 ms so the oscillator stops on a whole cycle, at a zero crossing."},
    {"headroomMode",
     "Sets the Harmonic core's partial phases: aligned, spread by Schroeder's rule or searched for the lowest peak."},
    {"quality",
     "Oversamples the shaper 4, 8 or 16 times: higher aliases less and costs more CPU; a WAV export uses 16."},
    {"refBassMode", "Plays a sine bass at Tune, ducked by each kick, while the host or sequencer runs; Half and Tech "
                    "gate it in time."},
    {"env{n}Time", "Sets how long the drawn envelope takes to play once after each hit, from 5 ms to 2 s."},
    {"env{n}Depth", "Scales what the envelope sends to its routes; below zero it plays the curve upside down."},
    {"lfoRate", "Sets one cycle's length in note values, from 8 bars to a 1/32, in Sync and Retrig."},
    {"lfoHz", "Sets the cycles per second in Free and Free R, from 0.05 to 20."},
    {"lfoMode",
     "Chooses its clock: the host's timeline, a restart on each hit, free-running Hz, or Hz restarted on each hit."},
    {"lfoShape", "Picks the LFO's wave: classic shapes, a fixed pattern of eight random steps, a drawn curve or a "
                 "smooth random drift."},
    {"lfoPhase", "Offsets the LFO's cycle: 90° starts it a quarter of the way in, 180° halfway."},
    {"lfoDepth", "Scales what the LFO sends to its routes; below zero it plays the shape upside down."},
}};

} // namespace dt
