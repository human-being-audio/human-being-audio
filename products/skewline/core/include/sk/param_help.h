// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace sk {

inline constexpr std::array<hba::core::ParamHelp, 53> kParamHelp{{
    {"macro{n}", "Moves whatever the modulation matrix routes it to, each destination by its route's amount."},
    {"captureLen",
     "Sets the capture length, halving bars until they fit the FFT: in Full 2.7 s at 48 kHz, or 5.5 s in Circular 1×."},
    {"padMode", "Crops overflow outside the capture in Linear 2× or wraps it around the loop in Circular 1×."},
    {"taper", "Applies a smooth Tukey fade to the capture edges to prevent splice clicks."},
    {"focus", "Sets the adaptive spectral peak threshold used to segment acoustic features."},
    {"cohesion", "Groups segments with similar group delay so entire notes and drum hits move intact."},
    {"freeze", "Holds the current capture for repeated playback or records a fresh window first if none is loaded."},
    {"reorderMode", "Chooses how detected spectral event clusters are permuted across original arrival slots."},
    {"reorder", "Continuously morphs each event cluster from its original time toward its permuted slot."},
    {"seed", "Selects the deterministic permutation used by Shuffle reorder mode."},
    {"phaseScale",
     "Leaves phase intact at 100%, aligns it at 0% and reverses it at −100% above the protected bass range."},
    {"phaseMix", "Blends the phase-scaling effect above the Sub Pivot frequency."},
    {"center", "Places the temporal center of zero-phase palindromes and reversals inside the capture window."},
    {"shear", "Applies a log-frequency group-delay slope that pulls highs or mids earlier or later in time."},
    {"unfold", "Displaces clusters proportionally to their peak amplitude so loud hits unfold past quiet ones."},
    {"bounce", "Modulates group delay periodically across log frequency to create multi-rate spectral echoes."},
    {"bounceRate", "Sets the number of periodic group-delay cycles across the audible spectrum."},
    {"bouncePhase", "Shifts the phase of the periodic group-delay modulation curve."},
    {"snap", "Pulls detected event clusters toward the nearest of the Grid's steps."},
    {"snapDiv", "Divides the capture, whatever its length, into this many equal steps for Snap."},
    {"warp{n}", "Offsets arrival time at one of 16 log-frequency control knots drawn across the spectrum."},
    {"stereoSpread", "Offsets left and right group delays symmetrically above Sub Pivot for spatial separation."},
    {"scrub", "Shifts the real-time playback readhead through the transformed capture buffer."},
    {"subPivot",
     "Protects bass through the pivot and fades in the effect up to twice that frequency, with full range at 20 Hz."},
    {"subMono", "Collapses energy below Sub Pivot to strict mono on the LR4 output crossover."},
    {"tilt", "Applies a 1 kHz-pivoted first-order spectral tilt across the transformed output."},
    {"crestSafe", "Matches RMS and softens peak spikes produced when zero-phase alignment stacks cosines."},
    {"mix", "Blends live dry input with transformed audio from the preceding capture window."},
    {"inputGain", "Scales level entering the capture buffer and envelope follower."},
    {"outputGain", "Scales final output level before the safety limiter."},
    {"limit", "Engages the 4× true-peak look-ahead safety limiter at Ceiling."},
    {"ceiling", "Sets the highest sample peak the output limiter allows."},
    {"motion", "Scales how far all four Motion modulators move their destinations."},
    {"envSens", "Sets how strongly input or sidechain level drives the Env modulation source."},
    {"envAttack", "Sets the 90% rise time of the Env follower."},
    {"envRelease", "Sets the 90% fall time of the Env follower."},
    {"envSource", "Chooses whether Env follows the main input or sidechain bus."},
    {"quality", "Caps maximum Giant-FFT size: Compact 64k, Standard 128k, or Full 256k."},
    {"glide", "Sets the 90% slide time of the MIDI Key modulation source."},
    {"mod{n}Speed", "Multiplies modulator speed in musical steps from ×0.25 to ×4."},
    {"mod{n}On", "Starts or stops the modulator."},
    {"mod{n}Rate", "Sets one cycle's length in note values."},
    {"mod{n}Phase", "Sets the modulator's starting phase."},
    {"mod{n}Depth", "Sets modulator send depth before Motion scaling."},
    {"mod{n}Shape", "Selects the modulator waveform or custom curve."},
    {"mod{n}Follow", "Plays another modulator's shape at the selected ratio instead of its own."},
    {"mod{n}Ratio", "Sets the cycle speed relative to the followed modulator, from a quarter to four times."},
    {"mod{n}Mode", "Chooses host sync, note retrigger, a one-shot envelope or a free clock with optional retrigger."},
    {"mod{n}Hz", "Sets the free clock speed from 0.05 to 20 cycles per second."},
    {"mod{n}Sustain", "Sets where the envelope waits for note release."},
    {"mod{n}Loop", "Repeats the envelope up to its sustain point while a note is held."},
    {"mod{n}Feel", "Plays each cycle straight, dotted or as a triplet."},
    {"mod{n}Swing", "Delays every other sixteenth in Sync and Retrig, from straight at 50% to maximum swing at 75%."},
}};

} // namespace sk
