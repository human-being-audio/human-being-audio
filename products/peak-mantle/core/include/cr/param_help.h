// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What each of Peak Mantle's parameters does to the sound, one sentence each (hba/core/param_help.h): the editor's
// hover text and a screen reader's description, and the manual's through docs/parameters.json. Each is checked
// against crest.h, engine/src (engine.cpp and the chirp, ott, clip and limit stages), and the shared Motion
// modulators (hba/core/motion.h, hba/dsp/lane_math.h).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace cr {

inline constexpr std::array<hba::core::ParamHelp, 68> kParamHelp{{
    {"macro{n}", "Moves whatever the matrix routes it to, each destination by its route's amount."},
    {"dispersion", "Brings in the chirp's allpass sections one by one, delaying some frequencies against others to "
                   "spread a transient."},
    {"chirpFocus", "Centres the band the chirp's sections spread across, evenly in octaves either side; Sub Anchor can "
                   "lift its low end."},
    {"chirpSpread",
     "Widens the chirp's sections from 0.35 to 2.6 octaves either side of Focus, smearing more of the spectrum."},
    {"subAnchor",
     "Keeps every chirp section at or above 1.45 times this frequency, and 75 Hz, so each one's peak delay sits above "
     "the sub."},
    {"chirpOrder", "Sets how many allpass sections the chirp uses at full Dispersion: more delay, more smear."},
    {"chirpPolarity",
     "Split sets alternate chirp sections' Q to 1.22 and 0.78 times Down's, so they ring sharper and broader in turn."},
    {"chirpOn", "Takes the chirp out, its sections gliding away with a 10 ms time constant; on or off, no frequency's "
                "level changes."},
    {"inputGain", "Sets the level into the stages and into the dry signal Mix blends; the follower and Auto-Gain hear "
                  "the input before it."},
    {"ottDepth", "Scales how far every band is compressed down and lifted up, from none to the full ratios."},
    {"ottTime", "Multiplies every band's attack and release, from a tenth to four times as long."},
    {"ottTilt", "Raises the high band and lowers the low band by half the setting each, the mid untouched, at any "
                "Depth."},
    {"lowXover", "Sets where the low band ends and the mid band starts: linear-phase in Precision latency, an LR4 "
                 "split in Direct."},
    {"highXover", "Sets where the mid band ends and the high band starts: linear-phase in Precision latency, an LR4 "
                  "split in Direct."},
    {"lowGain",
     "Raises or lowers the low band by up to 12 dB at any Depth, without changing what its compressor hears."},
    {"midGain",
     "Raises or lowers the mid band by up to 12 dB at any Depth, without changing what its compressor hears."},
    {"highGain",
     "Raises or lowers the high band by up to 12 dB at any Depth, without changing what its compressor hears."},
    {"lowDownThresh", "Sets the level above which the low band is turned down by Down Ratio, over a 4 dB soft knee."},
    {"midDownThresh", "Sets the level above which the mid band is turned down by Down Ratio, over a 4 dB soft knee."},
    {"highDownThresh", "Sets the level above which the high band is turned down by Down Ratio, over a 4 dB soft knee."},
    {"ottDownRatio", "Sets how hard a band over its Down threshold is turned down: at 4 and full Depth, 8 dB over "
                     "comes out 2 dB over."},
    {"lowUpThresh",
     "Sets the level below which the low band is lifted by Up Ratio, held at least 2 dB under its Down threshold."},
    {"midUpThresh",
     "Sets the level below which the mid band is lifted by Up Ratio, held at least 2 dB under its Down threshold."},
    {"highUpThresh",
     "Sets the level below which the high band is lifted by Up Ratio, held at least 2 dB under its Down threshold."},
    {"ottUpRatio", "Sets how far a quiet band is lifted: at 3 and full Depth, 9 dB under rises 6 dB; never over 18 dB, "
                   "none below -78 dBFS."},
    {"clipDrive",
     "Raises the level into the clipper by up to 24 dB and does not take it back, so more of it is clipped."},
    {"clipThresh", "Sets the level, from -18 to 0 dBFS, at which the clipper rounds the peaks off."},
    {"clipKnee",
     "Widens the rounded shoulder below Threshold so clipping starts earlier and gentler; Hard ignores it."},
    {"clipMasking",
     "In Perceptual, cuts more of each over inside four frequency regions, most where louder sound hides the cut."},
    {"clipMode", "Picks the clipper: Perceptual cuts overs where louder sound hides them, or a hard, soft or "
                 "asymmetric warm curve."},
    {"clipMix", "Blends the signal before Drive and the clipper back under the clipped one; at 0% the clipper is out."},
    {"clipOn", "Takes the clipper out, keeping its delay in Precision latency so the latency stays the same."},
    {"clipPostTilt",
     "Tilts the clipped signal around 1 kHz, up to 3 dB at each end: positive brightens, negative darkens."},
    {"ceiling", "Sets the highest peak the limiter lets out, between samples in Precision latency; Auto-Gain, Mix and "
                "Output follow."},
    {"limRelease", "Sets how fast the limiter's gain recovers after a peak, as a time constant from 10 to 500 ms."},
    {"limLink",
     "Gives both channels the same gain reduction at 100%, keeping the image; at 0% each side limits alone."},
    {"limAutoRel",
     "Stretches the limiter's release up to 3.8 times, 0.85 s at most, the more gain it keeps taking off."},
    {"limitOn", "Takes the limiter out, so peaks are no longer held under the ceiling; the latency stays the same."},
    {"mix", "Blends the dry signal, after Input and delayed to line up, with the processed one."},
    {"outputGain",
     "Sets the level of everything that leaves, dry and processed, after the limiter, so it can go past the ceiling."},
    {"autoGain",
     "Turns the processed signal up or down, by up to 18 dB, to the input's loudness over the last 400 ms."},
    {"motion", "Scales how far all four modulators move their destinations, from still to their full depth."},
    {"envSens", "Scales the level the follower reads by up to 24 dB either way, so Env rises further for the same "
                "signal."},
    {"ottAttack", "Sets how fast a band's gain moves into more compression or lift, times Time; lows slower, highs "
                  "faster."},
    {"ottRelease", "Sets how fast a band's gain eases back as compression or lift lets go, times Time; lows slower, "
                   "highs faster."},
    {"mod{n}Speed", "Reads the modulator's cycle faster or slower in musical steps, from a quarter to four times."},
    {"latencyMode", "Direct adds no delay; Precision adds 256 samples for linear-phase bands, oversampled clipping "
                    "and look-ahead."},
    {"oversample", "Runs the clipper's curve at 1, 4 or 8 times the sample rate in Precision latency: higher aliases "
                   "less, costs more."},
    {"mixLock", "Keeps Mix where it is when another preset loads."},
    {"delta", "Plays only what the processing changes: the processed signal minus the lined-up dry, whatever Mix is."},
    {"envSource",
     "Chooses what the follower hears: the input before Input, or the host's sidechain when one is connected."},
    {"envAttack", "Sets how fast Env rises toward a louder level: the time it takes to go 90% of the way."},
    {"envRelease", "Sets how fast Env falls toward a quieter level: the time it takes to go 90% of the way."},
    {"peerBus", "Shares this instance's loudness, headroom and 24-band spectrum on one of four slots; the sound is "
                "unchanged."},
    {"glide", "Sets how slowly the Key source slides to a new note: the time it takes to go about 63% of the way."},
    {"mod{n}On", "Starts or stops the modulator; stopped, it sends nothing to its routes."},
    {"mod{n}Rate",
     "Sets one cycle's length in note values, from 32 bars to a 1/32, in every mode but Free and Free R."},
    {"mod{n}Phase", "Shifts the cycle against its clock: 90° starts a quarter of the way in, 180° halfway."},
    {"mod{n}Depth", "Sets how far the modulator moves its destinations, before Motion scales it."},
    {"mod{n}Shape", "Picks the modulator's wave: classic shapes, eight random steps, a drawn curve, a smooth random "
                    "drift or an ADSR."},
    {"mod{n}Follow", "Plays another modulator's shape, on its clock and at Ratio, in place of this one's own."},
    {"mod{n}Ratio",
     "Sets how fast a following modulator runs against the one it follows, from a quarter to four times."},
    {"mod{n}Mode", "Chooses its clock: the host's timeline, a restart on each MIDI note, a one-shot envelope, or Hz, "
                   "free or restarted."},
    {"mod{n}Hz",
     "Sets the cycles per second in Free and Free R, 0.05 to 20 before Speed; settings above 20 play as 20."},
    {"mod{n}Sustain", "Sets where an Envelope-mode shape holds while the note is held; at 100% it plays through once."},
    {"mod{n}Loop", "Repeats an Envelope-mode shape up to its sustain point while the note is held."},
    {"mod{n}Feel", "Plays the length straight, dotted (half as long again) or as a triplet (two thirds as long)."},
    {"mod{n}Swing", "Delays every second sixteenth in Sync and Retrig: 50% and under plays straight, 75% and over the "
                    "most."},
}};

} // namespace cr
