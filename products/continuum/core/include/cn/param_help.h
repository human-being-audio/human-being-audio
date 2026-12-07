// SPDX-License-Identifier: AGPL-3.0-or-later
// What each of Continuum's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against engine/src/engine.cpp, engine/src/sculpt.cpp, cn/dsp_law.h and the shared Motion modulators
// (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace cn {

inline constexpr std::array<hba::core::ParamHelp, 58> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"morph", "Moves the sound from the input toward what the engine makes of it: the target, the convolution or the "
              "sculpture."},
    {"transportShift", "Shifts the transported partials up or down by up to two octaves, in Transport and Cascade."},
    {"phaseCoherence", "Locks the phases around each spectral peak in Transport and Cascade, so held tones stay clear "
                       "rather than phasey."},
    {"otSharpness",
     "Makes the transport pair the loudest peaks of input and target more strictly, so the move centres on them."},
    {"ampLock",
     "Keeps the transported sound as loud as the input; lower lets its level move toward the target's with Morph."},
    {"otFormant",
     "Keeps the input's tone colour on the transported sound while its partials move, so a voice keeps its vowel."},
    {"feedback", "Feeds the transported spectrum back into the input's, so the sound swells and rings on, in Transport "
                 "and Cascade."},
    {"mix", "Blends the dry input with Continuum's sound, the dry delayed to line up with it."},
    {"corpusX", "Moves across the corpus grid from dark impulses to bright ones, in Corpus and Cascade."},
    {"corpusY", "Moves across the corpus grid from smooth impulses to rough, noisy ones, in Corpus and Cascade."},
    {"corpusFollow",
     "Pulls the corpus position toward the input's own brightness and noisiness; at 100% the input steers it."},
    {"kernelLen",
     "Sets how long each corpus impulse rings before it dies away: short is a tight knock, long a ringing body."},
    {"corpusDamp", "Darkens the corpus impulses: their highs die away sooner, and more so the further into the tail."},
    {"cascadeBalance",
     "Shares Morph out in Cascade between the transport and the corpus after it: higher is more Corpus."},
    {"stereoDecor", "Pulls left and right apart: spreads Transport's phases between the channels and plays Corpus's "
                    "impulses in stereo."},
    {"outputGain", "Sets the level of everything that leaves, dry and wet, before the limiter."},
    {"delayWarp", "Sets how hard Sculpt reshapes the phrase; its sign moves parts earlier or later, or folds or "
                  "reverses in Palindrome."},
    {"echoRate",
     "Spaces Spectral Echo's echoes, before and after each sound, at the phrase length divided by this number."},
    {"sculptSpread", "Spreads the sculpture between left and right above 140 Hz, across pitch in Group Delay, and "
                     "roughens Phase Cloud."},
    {"sculptAmpWeight", "In Group Delay, lets a peak's loudness rather than its pitch decide how far it moves; in "
                        "Spectral Echo, louder echoes."},
    {"sculptPos", "Moves where in the loop the sculpture plays from, all the way round."},
    {"freeze", "Holds the input's spectrum still, so Transport and Cascade keep morphing the last moment played."},
    {"sculptSync", "Loops the sculpture in time with the host's bars; off, it loops on its own clock."},
    {"motion", "Scales how far all six modulators move their destinations, from still to their full depth."},
    {"subSplit",
     "Sets where Sub Shield splits, from 40 to 200 Hz: below it the sound stays mono and skips the engines."},
    {"transientBypass",
     "Lets up to this much of each detected hit pass around the engine untouched, so drums stay sharp."},
    {"transientSens", "Lowers the threshold for what counts as a hit, so Trans Bypass catches softer ones."},
    {"filterHz", "Sets the cutoff of the filter on Continuum's sound, after the engine and before Width and Mix."},
    {"filterRes", "Raises the filter's peak at its cutoff, from none to a narrow ring."},
    {"toneTilt",
     "Leans Continuum's sound around 1 kHz: positive lifts the highs and dips the lows, each by half the amount."},
    {"width", "Scales the width of Continuum's sound above the sub: 0% is mono, 100% as it is, 200% twice the side."},
    {"ceiling", "Sets the highest true peak the limiter lets out."},
    {"engineMode", "Picks the engine: Transport morphs toward a target, Corpus convolves, Sculpt reshapes a capture, "
                   "Cascade runs both."},
    {"targetSource",
     "Picks what Transport moves toward: a built-in sound, the sidechain, a held spectrum or the sculpture."},
    {"targetBank", "Picks the built-in sound Transport moves toward, pitched to the last MIDI note."},
    {"corpusWorld", "Picks the set of impulses Corpus convolves with; a loaded file takes its place."},
    {"sculptMode", "Picks how Sculpt reshapes the phrase: moving frequencies in time, folding or reversing it, echoes, "
                   "or scattered phase."},
    {"filterMode", "Picks the filter's response: low-pass, band-pass, high-pass or notch."},
    {"subShield", "Keeps everything below Mono Below mono and out of the engines, with the dry phase-matched so Mix "
                  "keeps the lows."},
    {"limit", "Holds the output under Ceiling with a look-ahead true-peak limiter; off, nothing limits the peaks."},
    {"captureBars", "Sets how much Capture records for Sculpt: the last 1, 2 or 4 bars at the host's tempo."},
    {"quality",
     "Sets the frame size of Transport and Corpus: 2048 points resolves pitch finer, 1024 has about half the latency."},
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

} // namespace cn
