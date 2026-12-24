// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One-sentence plain-English help strings for every Orbit Tension parameter (manual, hover tips, screen readers).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace co {

inline constexpr std::array<hba::core::ParamHelp, 122> kParamHelp{{
    // Macros
    {"macro1", "Drives the first programmable performance macro across its matrix routes."},
    {"macro2", "Drives the second programmable performance macro across its matrix routes."},
    {"macro3", "Drives the third programmable performance macro across its matrix routes."},
    {"macro4", "Drives the fourth programmable performance macro across its matrix routes."},
    {"macro5", "Drives the fifth programmable performance macro across its matrix routes."},
    {"macro6", "Drives the sixth programmable performance macro across its matrix routes."},
    {"macro7", "Drives the seventh programmable performance macro across its matrix routes."},
    {"macro8", "Drives the eighth programmable performance macro across its matrix routes."},

    // Morph Field & Cross-Feedback Topology
    {"morph",
     "Transforms geometry, harmonic ratios, delay constellations, and engine character across all four nodes."},
    {"swirl", "Intensifies quadrature phase coupling and cross-node stereo animation across all four nodes."},
    {"topology", "Wires Nodes A, B, C, and D in Serial, Dual parallel, Quad parallel, or Cross-matrix flow."},
    {"fbBtoA", "Sends bipolar feedback from Node B back into Node A through saturating protection."},
    {"fbDtoC", "Sends bipolar feedback from Node D back into Node C through saturating protection."},
    {"fbSpiral", "Sends bipolar global feedback around the entire four-node loop under the passive energy tank."},
    {"envToMorph", "Applies bipolar envelope-follower modulation from input or sidechain onto the Morph axis."},
    {"freeze", "Locks delay, vortex, and halo buffers into a sustained texture loop while engaged."},

    // Node A
    {"nodeAEngine", "Selects which of the eight modulation, resonance, or space processors runs in Node A."},
    {"nodeARate", "Sets the modulation rate, delay time, or orbit speed of Node A."},
    {"nodeADepth", "Controls sweep depth, pitch shift, or nonlinear entrainment intensity in Node A."},
    {"nodeASpread", "Widens stereo quadrature offset, cavity spacing, or tap dispersion in Node A."},
    {"nodeAFeedback", "Adjusts bipolar internal regeneration or resonant damping inside Node A."},
    {"nodeALevel", "Sets the output gain contribution of Node A into the routing graph."},

    // Node B
    {"nodeBEngine", "Selects which of the eight modulation, resonance, or space processors runs in Node B."},
    {"nodeBRate", "Sets the modulation rate, delay time, or orbit speed of Node B."},
    {"nodeBDepth", "Controls sweep depth, pitch shift, or nonlinear entrainment intensity in Node B."},
    {"nodeBSpread", "Widens stereo quadrature offset, cavity spacing, or tap dispersion in Node B."},
    {"nodeBFeedback", "Adjusts bipolar internal regeneration or resonant damping inside Node B."},
    {"nodeBLevel", "Sets the output gain contribution of Node B into the routing graph."},

    // Node C
    {"nodeCEngine", "Selects which of the eight modulation, resonance, or space processors runs in Node C."},
    {"nodeCRate", "Sets the modulation rate, delay time, or orbit speed of Node C."},
    {"nodeCDepth", "Controls sweep depth, pitch shift, or nonlinear entrainment intensity in Node C."},
    {"nodeCSpread", "Widens stereo quadrature offset, cavity spacing, or tap dispersion in Node C."},
    {"nodeCFeedback", "Adjusts bipolar internal regeneration or resonant damping inside Node C."},
    {"nodeCLevel", "Sets the output gain contribution of Node C into the routing graph."},

    // Node D
    {"nodeDEngine", "Selects which of the eight modulation, resonance, or space processors runs in Node D."},
    {"nodeDRate", "Sets the modulation rate, delay time, or orbit speed of Node D."},
    {"nodeDDepth", "Controls sweep depth, pitch shift, or nonlinear entrainment intensity in Node D."},
    {"nodeDSpread", "Widens stereo quadrature offset, cavity spacing, or tap dispersion in Node D."},
    {"nodeDFeedback", "Adjusts bipolar internal regeneration or resonant damping inside Node D."},
    {"nodeDLevel", "Sets the output gain contribution of Node D into the routing graph."},

    // Tone & Space
    {"subShieldHz", "Sets the Linkwitz-Riley crossover frequency below which sub-bass bypasses wet stereo processing."},
    {"filterModel", "Chooses one of twenty-three shared studio post-filter topologies or bypasses filtering."},
    {"filterCutoff", "Sets the cutoff, center, comb pitch, or shift frequency of the post-filter in hertz."},
    {"filterRes", "Adjusts resonance peak, comb feedback, or feedback intensity on the post-filter."},
    {"tilt", "Applies a 1 kHz bilinear tilt shelf to darken or brighten the wet signal balance."},
    {"width", "Scales Mid/Side stereo spread of the wet signal from mono up to 200 percent."},
    {"drive", "Pushes asymmetric ESP bus saturation inside the cross-feedback stage for harmonic grit."},

    // Output, Follower & Motion Speeds
    {"duck", "Attenuates the wet signal dynamically when input or sidechain audio exceeds the follower."},
    {"mix", "Blends between the latency-compensated dry signal and the processed wet field."},
    {"outputGain", "Trims the final stereo output level in decibels."},
    {"motion", "Scales overall modulation depth sent by all four Motion curve modulators."},
    {"envSens", "Adjusts pre-gain sensitivity of the envelope follower in decibels."},
    {"mod1Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 1."},
    {"mod2Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 2."},
    {"mod3Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 3."},
    {"mod4Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 4."},

    // Setup
    {"springMode", "Switches the Orbital Morph Orb between Latch hold and critically damped Spring return."},
    {"springTime", "Sets how quickly the Orbital Morph Orb returns to rest when Spring mode is active."},
    {"tempoSync",
     "Locks rhythmic node rates and delay times to host tempo divisions, with no delay longer than a second."},
    {"subLock", "Keeps low frequencies below the Mono Below crossover dry and mono-centered."},
    {"mixLock", "Preserves the current Mix setting while stepping through factory and user presets."},
    {"filterShape",
     "Moves the Morph model from low-pass to high-pass, or sets a Vari model's slope; other models ignore it."},
    {"envSource", "Selects whether the envelope follower listens to the main input or external sidechain."},
    {"envAttack", "Sets how fast the envelope follower rises on incoming transients in milliseconds."},
    {"envRelease", "Sets how smoothly the envelope follower decays after transients in milliseconds."},
    {"inputGain", "Trims the stereo input level entering the four-node feedback network in decibels."},
    {"limit", "Engages protective soft peak limiting at the stereo output ceiling."},
    {"ceiling", "Sets the maximum output peak ceiling of the protective limiter in decibels."},
    {"glide", "Smooths MIDI Key modulation transitions in milliseconds."},
    {"quality", "Oversamples wet drive at 1, 2 or 4 times the host rate: higher aliases less and costs more CPU."},

    // Mod 1..4
    {"mod1On", "Enables or mutes Motion modulator 1 without clearing its matrix routes."},
    {"mod1Rate", "Sets the musical bar or beat cycle length of Motion modulator 1 when synced."},
    {"mod1Phase", "Offsets the starting waveform phase of Motion modulator 1 in degrees."},
    {"mod1Depth", "Scales the output amplitude of Motion modulator 1 before the matrix."},
    {"mod1Shape", "Selects a stock curve, step sequence, drift, ADSR, or custom shape for Mod 1."},
    {"mod1Follow", "Locks Motion modulator 1 clock phase to another Motion modulator."},
    {"mod1Ratio", "Multiplies or divides Motion modulator 1 speed relative to its followed modulator."},
    {"mod1Mode", "Selects host Sync, note Retrig, Envelope, Free, or Free Retrig timing for Mod 1."},
    {"mod1Hz", "Sets the free-running frequency of Motion modulator 1 in hertz."},
    {"mod1Sustain", "Sets the sustain level of Motion modulator 1 when running as an envelope."},
    {"mod1Loop", "Loops the envelope segment of Motion modulator 1 while a trigger is held."},
    {"mod1Feel", "Applies straight, dotted, or triplet rhythm scaling to Motion modulator 1."},
    {"mod1Swing", "Shifts off-beat timing forward on Motion modulator 1 for swung motion."},

    {"mod2On", "Enables or mutes Motion modulator 2 without clearing its matrix routes."},
    {"mod2Rate", "Sets the musical bar or beat cycle length of Motion modulator 2 when synced."},
    {"mod2Phase", "Offsets the starting waveform phase of Motion modulator 2 in degrees."},
    {"mod2Depth", "Scales the output amplitude of Motion modulator 2 before the matrix."},
    {"mod2Shape", "Selects a stock curve, step sequence, drift, ADSR, or custom shape for Mod 2."},
    {"mod2Follow", "Locks Motion modulator 2 clock phase to another Motion modulator."},
    {"mod2Ratio", "Multiplies or divides Motion modulator 2 speed relative to its followed modulator."},
    {"mod2Mode", "Selects host Sync, note Retrig, Envelope, Free, or Free Retrig timing for Mod 2."},
    {"mod2Hz", "Sets the free-running frequency of Motion modulator 2 in hertz."},
    {"mod2Sustain", "Sets the sustain level of Motion modulator 2 when running as an envelope."},
    {"mod2Loop", "Loops the envelope segment of Motion modulator 2 while a trigger is held."},
    {"mod2Feel", "Applies straight, dotted, or triplet rhythm scaling to Motion modulator 2."},
    {"mod2Swing", "Shifts off-beat timing forward on Motion modulator 2 for swung motion."},

    {"mod3On", "Enables or mutes Motion modulator 3 without clearing its matrix routes."},
    {"mod3Rate", "Sets the musical bar or beat cycle length of Motion modulator 3 when synced."},
    {"mod3Phase", "Offsets the starting waveform phase of Motion modulator 3 in degrees."},
    {"mod3Depth", "Scales the output amplitude of Motion modulator 3 before the matrix."},
    {"mod3Shape", "Selects a stock curve, step sequence, drift, ADSR, or custom shape for Mod 3."},
    {"mod3Follow", "Locks Motion modulator 3 clock phase to another Motion modulator."},
    {"mod3Ratio", "Multiplies or divides Motion modulator 3 speed relative to its followed modulator."},
    {"mod3Mode", "Selects host Sync, note Retrig, Envelope, Free, or Free Retrig timing for Mod 3."},
    {"mod3Hz", "Sets the free-running frequency of Motion modulator 3 in hertz."},
    {"mod3Sustain", "Sets the sustain level of Motion modulator 3 when running as an envelope."},
    {"mod3Loop", "Loops the envelope segment of Motion modulator 3 while a trigger is held."},
    {"mod3Feel", "Applies straight, dotted, or triplet rhythm scaling to Motion modulator 3."},
    {"mod3Swing", "Shifts off-beat timing forward on Motion modulator 3 for swung motion."},

    {"mod4On", "Enables or mutes Motion modulator 4 without clearing its matrix routes."},
    {"mod4Rate", "Sets the musical bar or beat cycle length of Motion modulator 4 when synced."},
    {"mod4Phase", "Offsets the starting waveform phase of Motion modulator 4 in degrees."},
    {"mod4Depth", "Scales the output amplitude of Motion modulator 4 before the matrix."},
    {"mod4Shape", "Selects a stock curve, step sequence, drift, ADSR, or custom shape for Mod 4."},
    {"mod4Follow", "Locks Motion modulator 4 clock phase to another Motion modulator."},
    {"mod4Ratio", "Multiplies or divides Motion modulator 4 speed relative to its followed modulator."},
    {"mod4Mode", "Selects host Sync, note Retrig, Envelope, Free, or Free Retrig timing for Mod 4."},
    {"mod4Hz", "Sets the free-running frequency of Motion modulator 4 in hertz."},
    {"mod4Sustain", "Sets the sustain level of Motion modulator 4 when running as an envelope."},
    {"mod4Loop", "Loops the envelope segment of Motion modulator 4 while a trigger is held."},
    {"mod4Feel", "Applies straight, dotted, or triplet rhythm scaling to Motion modulator 4."},
    {"mod4Swing", "Shifts off-beat timing forward on Motion modulator 4 for swung motion."},
}};

} // namespace co
