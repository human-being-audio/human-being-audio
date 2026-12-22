// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Subprint's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against engine/src/engine.cpp, dsp_law.h, the plug-in's processor and the shared lane timing (hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace ln {

inline constexpr std::array<hba::core::ParamHelp, 80> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"filt1Hz",
     "Sets Filter 1's cutoff, the comb's pitch in Comb, the vowel in Formant, the shift in FreqShift (none at "
     "600 Hz)."},
    {"filt1Res", "Sharpens Filter 1 at the cutoff: a higher peak, a narrower band or notch; Comb rings longer, Formant "
                 "vowels narrow."},
    {"drive",
     "Pushes what leaves Filter 1 into the Drive Type's curve, fully blended in by 80%, its level partly made up."},
    {"tone", "Brightens the core in its engine's own way (pulse width, sync, FM, fold) and sets VariSlope's slope."},
    {"filt2Hz", "Sets the frequency of Filter 2, after the drive: its notches, corner, band, phaser stages or peak."},
    {"filt2Res", "Narrows Filter 2's notches and band, sharpens its low-pass, deepens the phaser and lifts the peak."},
    {"genMix",
     "Crossfades from the live core to the printed strata at equal power; it does nothing until there is a print."},
    {"subLevel", "Sets the level of the mono sine sub, locked in phase to the note you play."},
    {"unison",
     "Brings up the six voices around the centre one, the outer pairs last, and widens the detune with them."},
    {"detune", "Spreads the seven voices in pitch, the outer pair up to 80 cents either way at full Unison."},
    {"subWarmth", "Adds the sub's second and third harmonics, so it reads on small speakers; the sub stays mono."},
    {"subSplit", "High-passes everything but the sub here at 24 dB per octave, so below it only the mono sub plays."},
    {"subPhase", "Turns the sub's phase, 0 to 360 degrees, to line it up against the sound above the split."},
    {"asym", "Skews the drive for even harmonics, more as Drive rises, the sign picking the side; Mid Drive and Metal "
             "Fuzz ignore it."},
    {"filt1Keytrack", "Moves Filter 1's cutoff with the note, fully at 100%, so the set cutoff is exact at F1."},
    {"motion", "Scales how far all six modulators move their destinations, from still to their full depth."},
    {"strataPos", "Moves the print's loop window from its start to its end; in Scrub it is the read point, in Freeze "
                  "where grains start."},
    {"strataSpan",
     "Sets how much of the print the loop plays, from 5% to all of it; in Freeze, how far Stretch scans."},
    {"strataPitch", "Shifts the print up to two octaves either way, changing a loop's speed too; Freeze keeps grain "
                    "length, Scrub ignores it."},
    {"strataFine", "Tunes the print up to a semitone either way, in cents; Scrub ignores it."},
    {"strataFade",
     "Crossfades the loop's end into its start in Forward and Reverse; in Scrub, smooths how the read point "
     "moves."},
    {"postDrive", "Soft-clips the printed strata (in Re-Sculpt, the whole re-sculpted sound), up to 5.5 times harder."},
    {"postTone", "Tilts the print's path around 900 Hz: right lifts the highs and cuts the lows, left the reverse."},
    {"strataSplit",
     "Sets the crossover where Hi-Strata and Lo-Strata blend the print in; Full and Re-Sculpt ignore it."},
    {"disperse",
     "Smears the phase above the sub through six all-pass stages tuned from Filter 1, leaving the level flat."},
    {"density", "Pulls the lows, mids and highs (split at 260 Hz and 2.8 kHz) toward a set balance and soft-saturates "
                "them."},
    {"width", "Widens the sound above the sub split from mono at 0, spreading the voices and Filter 2's two cutoffs "
              "apart."},
    {"glide", "Sets how fast the pitch slides to a new note: the time it takes to go 63% of the way."},
    {"attack", "Sets how fast a note rises to full level; the rise takes about three times the time shown."},
    {"decay", "Sets how fast the level falls to Sustain after the attack: the time it takes to fall 63% of the way."},
    {"sustain", "Sets the level a held note settles to after the decay, as a share of full level."},
    {"release", "Sets how fast the level dies after the note ends: the time it takes to fall 63% of the way."},
    {"padX",
     "Left to right: both filters in Sculpt, Tone and Detune in Reese, Strata Pos, Filter 1 in Disperse, the sub "
     "in Abyss."},
    {"padY",
     "Bottom to top: Drive in Sculpt, Filter 2 in Reese, Gen Mix in Strata, Disperse in Disperse, Filter 1 down "
     "in Abyss."},
    {"padProgram", "Picks what the XY pad moves: the filters and drive, the reese, the strata, the dispersion, or the "
                   "sub."},
    {"coreMode",
     "Picks the seven-voice oscillator: detuned saws, pulses, soft or hard sync, FM, a wavefolder or formant "
     "bursts."},
    {"filt1Mode", "Picks Filter 1's model: low-pass, ladder, variable slope, staggered bands, band-pass, notch, vowel, "
                  "comb or shifter."},
    {"driveType", "Picks the drive's curve: tubes, folds, clips, a sine, a rectifier, two pedal circuits or a crush "
                  "that tracks the note."},
    {"filt2Mode",
     "Picks Filter 2's model: two notches, one notch, 12 dB low-pass, band-pass, a 12-pole phaser or a peak."},
    {"outputGain", "Sets the level of everything, sub included, before the limiter, from -18 to +6 dB."},
    {"strataDir",
     "Plays the print's window forward, backward, back and forth, at Strata Pos as it moves, or as grains."},
    {"strataBlend",
     "Blends the print in across the whole band, only above Strata Split or only below it, in Parallel."},
    {"strataRoute",
     "Plays the print beside the live chain, or feeds it through Filter 1, the drive, Filter 2, Disperse "
     "and Density."},
    {"strataKeytrack",
     "Transposes the print with the notes you play, from the note it was printed on (not in Scrub); off, it keeps its "
     "pitch."},
    {"printBars", "Sets how many bars, at the host's tempo, the next print records: 1, 2 or 4."},
    {"ampVelocity", "Sets how much velocity sets the level: at 0 every note plays full, at 100% the level follows it."},
    {"limit", "Holds peaks, between samples too, under the ceiling with a look-ahead limiter; off, a soft clip from +6 "
              "dBFS remains."},
    {"ceiling", "Sets the highest peak the limiter lets out, counting the peaks between samples."},
    {"grainLen", "Sets each Freeze grain's length, 8 to 500 ms, or a note value from 1/128 to 1/2 with Grain Sync."},
    {"grainOverlap", "Sets how many grains overlap: below 1 they leave gaps, above 1 they stack into a denser cloud."},
    {"grainStretch",
     "Moves the Freeze grains through the window at up to twice the print's speed, backward below zero."},
    {"grainShape", "Shapes each grain's fade: a sharp pluck at 0, a smooth sine at 50%, a flat top with short ramps at "
                   "100%."},
    {"grainSpray",
     "Scatters each grain's start at random, up to 0.45 s away, and loosens their timing unless Grain Sync "
     "is on."},
    {"grainReverse", "Sets the share of Freeze grains that play backward, from none to all."},
    {"grainSpread", "Pans the Freeze grains alternately left and right, wider as it rises."},
    {"grainSync", "Locks the grain length to note values at the host's tempo and steadies the grains' timing."},
    {"padTouch", "On while the XY pad is pressed; with Touch Play on and no key held, it plays the last note played "
                 "or the Drone Key."},
    {"touchPlay", "Lets a press on the XY pad play a note when no key is held; off, the pad only moves the sound."},
    {"padHold", "Keeps a note sounding without a keyboard until switched off: the last note played, or the Drone Key."},
    {"droneNote",
     "Sets the note Drone Hold and, with Touch Play on, the pad play, C1 to B1, until a MIDI note takes over."},
    {"playMode", "Plays one note, one note that changes pitch without restarting when notes overlap, or four with the "
                 "sub on the lowest."},
    {"glideMode", "Glides between every two notes, or only between notes that overlap."},
    {"bendRange", "Sets how far the pitch wheel bends, from 2 to 24 semitones each way."},
    {"octave", "Shifts every note, sub included, down two octaves, down one, not at all, or up one."},
    {"quality", "Oversamples the oscillators, both filters and the drive 2, 4 or 8 times: higher aliases less, costs "
                "more CPU."},
    {"mod{n}On", "Starts or stops the modulator; stopped, it sends nothing to its routes."},
    {"mod{n}Rate",
     "Sets one cycle's length in note values, from 32 bars to a 1/32, in every mode but Free and Free R."},
    {"mod{n}Phase", "Shifts the modulator along its cycle, 0 to 360 degrees: 180 plays it half a cycle ahead."},
    {"mod{n}Depth", "Sets how far the modulator moves its destinations, before Motion scales it."},
    {"mod{n}Shape",
     "Picks the modulator's wave: classic shapes, random steps, a drawn curve, a smooth random drift or an "
     "ADSR."},
    {"mod{n}Follow", "Plays another modulator's shape, at Ratio, in place of this one's own."},
    {"mod{n}Ratio",
     "Sets how fast a following modulator runs against the one it follows, from a quarter to four times."},
    {"mod{n}Mode",
     "Chooses its clock: the host's timeline, a restart on each note, a one-shot envelope, or Hz, free or restarted."},
    {"mod{n}Hz", "Sets the cycles per second in Free and Free R, from 0.01 to 20."},
    {"mod{n}Sustain", "Sets where an Envelope-mode shape holds while the note is held."},
    {"mod{n}Loop", "Repeats an Envelope-mode shape up to its sustain point while the note is held."},
    {"mod{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"mod{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"mod{n}Swing", "Delays every second sixteenth in Sync and Retrig: 50% plays straight, 75% the most."},
}};

} // namespace ln
