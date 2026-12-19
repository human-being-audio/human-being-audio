// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Torus Glide's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against engine/src (engine.cpp, modes.cpp, mpe_output.cpp), manifold.h, chord_matrix.cpp, pad.h, modulators.h,
// the processor's MIDI and voicing-pack handling, and the shared lane timing (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace tg {

inline constexpr std::array<hba::core::ParamHelp, 64> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"mode", "Chooses the instrument: Spiral's endless climb, Copedent's five voices bending between chords, or "
             "Möbius' wrapping turn."},
    {"rootKey",
     "Sets the key Scale Gravity is built on and the note, in octave 2, the pad's drone plays with no key held."},
    {"scale", "Sets the notes Scale Gravity pulls the gliding voices toward, in Scale Wells and Hybrid only."},
    {"timbre", "Picks the wave every oscillator plays: saw, sine, formant, FM fold, pulse, bell or organ."},
    {"filterHz", "Sets the body filter's cutoff, FreqShift's shift (155 Hz per octave from 800 Hz) and the Formant "
                 "timbre's formant."},
    {"filterRes", "Sharpens the filter at its cutoff (higher peak, narrower band or notch), steepens VariSlope and "
                  "feeds FreqShift back."},
    {"drive", "Drives the stereo body into the Shaper up to 7.5 times hotter; also deepens Wavefold, Glass Bell and "
              "Post-P1."},
    {"space", "Adds a chorus and a diffusing reverb to the body above the sub: more is wetter and rings longer."},
    {"spiralDir", "Makes Spiral climb for ever, fall for ever or swing up a step and back each loop; Fall also turns "
                  "Möbius backwards."},
    {"loopBars", "Sets the loop in bars of host tempo: one Spiral step, one Auto-Morph turn of Möbius, one cycle of "
                 "the Risset gate."},
    {"spiralRatio",
     "Sets the interval Spiral's seven partials are stacked by, which is also how far each loop climbs."},
    {"spiralStack",
     "Stacks Spiral on up to five chord tones, from the root alone to a minor ninth, each its own climbing bank."},
    {"bellCenter", "Sets the pitch where Spiral's partials and Möbius' copies are loudest; Spiral's moves 0.75 octave "
                   "per octave played."},
    {"bellWidth",
     "Widens the bell so more of Spiral's partials or Möbius' copies sound at once; narrow, one tone dominates."},
    {"phaseOffset",
     "Starts the loop further in: 50% puts Spiral, Möbius' turn and the Risset gate half a loop ahead of the host."},
    {"rissetGate",
     "Pulses the level in beats that quicken across each loop; more deepens them, to -18 dB on the body at full."},
    {"voicingPack",
     "Loads a set of four chord scenes for Copedent and Möbius, replacing the scenes you edited or captured."},
    {"morph", "Glides the voices through Scenes A to D in Copedent (A at 0, D at 100%); in Möbius it sets or offsets "
              "the turn."},
    {"morphAuto",
     "Turns Möbius round its four scenes once per loop, with Morph as an offset; off, Morph alone places it."},
    {"gravity", "Bends the gliding voices to linger on Gravity Mode's notes and hurry between them; Copedent and "
                "Möbius only."},
    {"gravityMode",
     "Chooses what Scale Gravity pulls toward: the Scale's notes, pure just ratios above voice 1, or both."},
    {"stagger", "Spreads when each voice moves in a scene change, in Stagger Order, like pedals pressed one after "
                "another."},
    {"staggerOrder", "Orders a staggered change: voice 1, 3, 2, 4 then 5 (Inner First), low to high, high to low, or "
                     "outer voices first."},
    {"anchorSub", "Holds voice 1, and the sub with it, on its Scene A note while the other four move; Copedent only."},
    {"detune", "Sets how far apart each line's two oscillators sit, up to 45 cents in all: more beats faster."},
    {"width", "Spreads the voices across the stereo field and widens each detuned pair; the sub below the crossover "
              "stays mono."},
    {"pulseWidth",
     "Sets the Pulse Sub timbre's duty cycle: 50% is a square, either end thinner; other timbres ignore it."},
    {"subAnchor", "Sets the level of the mono sine sub that follows voice 1, low-passed at Sub X-Over."},
    {"subWarmth", "Saturates the sub for harmonics small speakers can play, low-passed at 2.6 times Sub X-Over, under "
                  "280 Hz."},
    {"subCutoff", "Sets the 24 dB/oct split between the mono sub below and the stereo body above, from 45 to 120 Hz."},
    {"driveModel",
     "Picks the curve Drive pushes the body through: saturation, folders, clip, asymmetric, wrap or rectifier."},
    {"filterMode",
     "Picks the body filter: low-pass 12 or 24 dB, band-pass, notch, ladder, five staggered bands, shifter "
     "or variable slope."},
    {"glideMs", "Sets how long the root takes to slide 90% of the way to a new key or bend; 0 jumps."},
    {"attackMs", "Sets how fast a note rises: the time to 90% of its level, from 2.5 ms to 3.5 s."},
    {"releaseMs", "Sets how long a released note takes to fall to -60 dB, from 100 ms to 20 s."},
    {"retrig", "Restarts the loop at each note played with no other key held, instead of following the host's bar."},
    {"limiter", "Holds the output's true peaks under -0.5 dBFS with a look-ahead limiter; off, a soft clip bounds it "
                "at 0 dBFS."},
    {"outputDb", "Sets the final level, from -24 to +6 dB, before the limiter or soft clip."},
    {"bypass", "Silences the instrument and ends any MPE notes it is sending, without changing a setting."},
    {"padProgram",
     "Chooses what the pad's X and Y play while touched or held: loop speed, chord morph, sub depth, gate or reverb."},
    {"padX", "Left to right: loop speed in Spiral and Möbius, Morph in Copedent, the sub in Abyss, the Risset gate, or "
             "Void's reverb."},
    {"padY", "Bottom to top: raises the filter in every world, plus the bell, Gravity, Stagger, Drive, Resonance or "
             "Detune."},
    {"padTouch", "Engages the pad's world while on; with Touch Play on and no key held it also plays a drone on the "
                 "Root Key, in octave 2."},
    {"touchPlay", "Lets a press on the pad play a drone when no key is held; off, the pad only moves the sound."},
    {"padHold", "Keeps the pad's world engaged, and the drone sounding with no key held, until switched off."},
    {"mod{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"quality", "Runs the Drive shaper at 2, 4 or 8 times the sample rate: higher aliases less and costs more CPU."},
    {"mpeOut",
     "Sends the five voices out as MPE notes on channels 2 to 6, bending as they glide, with CC74 following Filter."},
    {"mpeRange",
     "Sets the MPE bend range the voices send, 12, 24 or 48 semitones; wider re-strikes a gliding voice less often."},
    {"keySwitch", "Makes MIDI notes C0 to D#0 glide to Scene A to D instead of playing, in Copedent and Möbius."},
    {"mod{n}On", "Starts or stops the modulator; stopped, it sends nothing to its routes."},
    {"mod{n}Rate",
     "Sets one cycle's length in note values, from 32 bars to a 1/32, in every mode but Free and Free R."},
    {"mod{n}Phase", "Sets where in its cycle the modulator starts."},
    {"mod{n}Depth", "Scales the modulator's output, and with it how far every route from it moves its destination."},
    {"mod{n}Shape", "Picks the modulator's wave: classic shapes, random steps, a drawn curve, a smooth random drift or "
                    "an ADSR."},
    {"mod{n}Follow", "Plays another modulator's shape and timing, at Ratio, in place of this one's own."},
    {"mod{n}Ratio",
     "Sets how fast a following modulator runs against the one it follows, from a quarter to four times."},
    {"mod{n}Mode", "Chooses its clock: the host's timeline, a restart on each new note, a one-shot envelope, or Hz, "
                   "free or restarted."},
    {"mod{n}Hz", "Sets the cycles per second in Free and Free R, from 0.01 to 20."},
    {"mod{n}Sustain", "Sets where an Envelope-mode shape holds while the note is held; at 100% it plays through once."},
    {"mod{n}Loop", "Repeats an Envelope-mode shape up to its sustain point while the note is held."},
    {"mod{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"mod{n}Swing", "Delays every second sixteenth in Sync and Retrig: 50% plays straight, 75% the most."},
}};

} // namespace tg
