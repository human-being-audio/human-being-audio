// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Backplane's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's hover
// text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked against
// engine/src/engine.cpp, engine/src/modules.h, bn/dsp_law.h and the shared Motion modulators (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace bn {

inline constexpr std::array<hba::core::ParamHelp, 61> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"splitMode", "Splits the input into lanes A, B and C: sines, transients and noise; three bands; sub, mid and "
                  "side; or three copies."},
    {"splitFocus",
     "In STN, sets how clearly tonal or sudden a sound must be to go to lane A or B: higher sends more to Noise."},
    {"splitLowHz", "Sets the low crossover in 3-Band and the sub split in M/S + Sub, from 40 to 800 Hz."},
    {"splitHighHz", "Sets the upper crossover in 3-Band, from 800 Hz to 12 kHz, kept at least 1.4 times Low Split."},
    {"perfX", "Pushes every slot's second control up or down together, by up to 35% of its travel."},
    {"perfY",
     "Pushes every slot's first and third controls up or down together, by up to 30% and 25% of their travel."},
    {"mix", "Blends the dry input with the processed lanes, the dry delayed and phase-matched to the split."},
    {"outputGain", "Sets the level of everything that leaves, dry and processed, before the limiter."},
    {"laneAMod{n}",
     "Picks the module in this slot of lane A, or Bypass; slot 1 feeds slot 2, and a change crossfades over 8 ms."},
    {"laneAAmt{n}", "Sets the slot's first control, named for its module: Drive, FM Index, Morph, Depth and so on; "
                    "Morph Y adds to it."},
    {"laneATone{n}", "Sets the slot's second control, usually where its module works: Cutoff, Center, Shift Hz and so "
                     "on; Morph X adds to it."},
    {"laneAChar{n}",
     "Sets the slot's third control, its module's character: Mix, Damp, Fold, Feedback and so on; Morph Y adds to it."},
    {"laneAGain", "Sets the level of lane A after its two slots, from -24 to +12 dB."},
    {"laneAWidth", "Sets the stereo width of lane A after its slots: 0% is mono, 100% as it is, 200% twice the side."},
    {"laneAMute", "Silences lane A with a short fade; muted, it stays silent even when soloed."},
    {"laneASolo", "Plays only the soloed lanes while any lane is soloed; with none soloed, every unmuted lane plays."},
    {"laneBMod{n}",
     "Picks the module in this slot of lane B, or Bypass; slot 1 feeds slot 2, and a change crossfades over 8 ms."},
    {"laneBAmt{n}", "Sets the slot's first control, named for its module: Drive, FM Index, Morph, Depth and so on; "
                    "Morph Y adds to it."},
    {"laneBTone{n}", "Sets the slot's second control, usually where its module works: Cutoff, Center, Shift Hz and so "
                     "on; Morph X adds to it."},
    {"laneBChar{n}",
     "Sets the slot's third control, its module's character: Mix, Damp, Fold, Feedback and so on; Morph Y adds to it."},
    {"laneBGain", "Sets the level of lane B after its two slots, from -24 to +12 dB."},
    {"laneBWidth", "Sets the stereo width of lane B after its slots: 0% is mono, 100% as it is, 200% twice the side."},
    {"laneBMute", "Silences lane B with a short fade; muted, it stays silent even when soloed."},
    {"laneBSolo", "Plays only the soloed lanes while any lane is soloed; with none soloed, every unmuted lane plays."},
    {"laneCMod{n}",
     "Picks the module in this slot of lane C, or Bypass; slot 1 feeds slot 2, and a change crossfades over 8 ms."},
    {"laneCAmt{n}", "Sets the slot's first control, named for its module: Drive, FM Index, Morph, Depth and so on; "
                    "Morph Y adds to it."},
    {"laneCTone{n}", "Sets the slot's second control, usually where its module works: Cutoff, Center, Shift Hz and so "
                     "on; Morph X adds to it."},
    {"laneCChar{n}",
     "Sets the slot's third control, its module's character: Mix, Damp, Fold, Feedback and so on; Morph Y adds to it."},
    {"laneCGain", "Sets the level of lane C after its two slots, from -24 to +12 dB."},
    {"laneCWidth", "Sets the stereo width of lane C after its slots: 0% is mono, 100% as it is, 200% twice the side."},
    {"laneCMute", "Silences lane C with a short fade; muted, it stays silent even when soloed."},
    {"laneCSolo", "Plays only the soloed lanes while any lane is soloed; with none soloed, every unmuted lane plays."},
    {"busFeedback",
     "Feeds each lane's output, softly limited, into the next lane's input: C into A, A into B and B into C."},
    {"filterHz", "Sets the cutoff of the filter on the summed lanes, before Tilt, Width and Mix."},
    {"filterRes", "Raises the filter's peak at its cutoff, from none to a narrow ring."},
    {"toneTilt",
     "Leans the summed lanes around 1 kHz: positive lifts the highs and dips the lows, each by half the amount."},
    {"width", "Scales the width of the summed lanes: 0% is mono, 100% as it is, 200% twice the side."},
    {"filterMode", "Picks the filter's response: low-pass, band-pass, high-pass or notch."},
    {"subShield",
     "Sums the processed sound below Mono Below to mono, with the dry phase-matched so Mix keeps the lows."},
    {"subSplit", "Sets where Sub Shield sums the processed lows to mono, from 40 to 200 Hz."},
    {"limit", "Holds the output under Ceiling with a look-ahead true-peak limiter; off, nothing limits the peaks."},
    {"ceiling", "Sets the highest true peak the limiter lets out."},
    {"motion", "Scales how far all six modulators move their destinations, from still to their full depth."},
    {"curveDrive", "Scales how hard every LUT-ADAA slot's Drive pushes into the drawn curve; other modules ignore it."},
    {"quality", "Oversamples the lane slots 1, 2 or 4 times: higher aliases less and costs more CPU."},
    {"auditionLoop",
     "Plays a built-in loop at the host's tempo into the input, so presets sound with nothing on the track."},
    {"mod{n}On", "Starts or stops the modulator; stopped, it sends nothing to its routes."},
    {"mod{n}Mode", "Chooses its clock: the host's timeline, a restart on each MIDI note, a one-shot envelope, or Hz, "
                   "free or restarted."},
    {"mod{n}Rate",
     "Sets one cycle's length in note values, from 32 bars to a 1/32, in every mode but Free and Free R."},
    {"mod{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"mod{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"mod{n}Swing", "Delays every second sixteenth in Sync and Retrig: 50% plays straight, 75% the most."},
    {"mod{n}Phase", "Sets where in its cycle the modulator starts."},
    {"mod{n}Depth", "Sets how far the modulator moves its destinations, before Motion scales it."},
    {"mod{n}Shape", "Picks the modulator's wave: classic shapes, eight random steps, a drawn curve, a smooth random "
                    "drift or an ADSR."},
    {"mod{n}Hz", "Sets the cycles per second in Free and Free R, from 0.01 to 20."},
    {"mod{n}Sustain", "Sets where an Envelope-mode shape holds while the note is held."},
    {"mod{n}Loop", "Repeats an Envelope-mode shape up to its sustain point while the note is held."},
    {"mod{n}Follow", "Plays another modulator's shape, at Ratio, in place of this one's own."},
    {"mod{n}Ratio",
     "Sets how fast a following modulator runs against the one it follows, from a quarter to four times."},
}};

} // namespace bn
