// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One-sentence plain-English help strings for every Nitride parameter (manual, hover tips, screen readers).
#pragma once

#include "hl/params.h"

#include <hba/core/param_help.h>

#include <array>

namespace hl {

inline constexpr std::array<hba::core::ParamHelp, kParamCount> kParamHelp{{
    // Bank 0: Macros
    {"macro1", "Drives the first programmable performance macro across its matrix routes."},
    {"macro2", "Drives the second programmable performance macro across its matrix routes."},
    {"macro3", "Drives the third programmable performance macro across its matrix routes."},
    {"macro4", "Drives the fourth programmable performance macro across its matrix routes."},
    {"macro5", "Drives the fifth programmable performance macro across its matrix routes."},
    {"macro6", "Drives the sixth programmable performance macro across its matrix routes."},
    {"macro7", "Drives the seventh programmable performance macro across its matrix routes."},
    {"macro8", "Drives the eighth programmable performance macro across its matrix routes."},

    // Bank 1: Oscillator A
    {"oscATable", "Selects one of sixteen wavetable families in the selected bank."},
    {"oscAPos", "Scans smoothly across the sixteen frames of the selected wavetable."},
    {"oscAModMode", "Chooses the real-time waveform modifier applied to Oscillator A."},
    {"oscAWarp", "Sets the bipolar depth of the selected Oscillator A waveform modifier."},
    {"oscALevel", "Adjusts Oscillator A gain into the dual-filter stage."},
    {"oscAPan", "Positions Oscillator A across the stereo field before filtering."},
    {"unisonVoices", "Stacks one, two, three, or five detuned copies of Oscillator A per note."},
    {"unisonDetune", "Tunes the stacked copies of Oscillator A apart, by up to 34 cents either way."},

    // Bank 2: Oscillator B & Strike
    {"oscBShape", "Selects the waveform of Oscillator B for audio output and thru-zero FM."},
    {"oscBPitch", "Tunes Oscillator B in semitones or harmonic FM ratios when Ratio Mode is on."},
    {"oscBFine", "Applies fine cent detuning to Oscillator B for animated beating and shimmer."},
    {"oscBFmAmt", "Modulates Oscillator A's frequency linearly through zero with Oscillator B."},
    {"oscBRingAmt", "Blends balanced ring modulation between Oscillator A and Oscillator B."},
    {"oscBLevel", "Adjusts direct Oscillator B level into the dual-filter stage."},
    {"strikeMode", "Selects the attack transient model or continuous LFSR air noise generator."},
    {"strikeLevel", "Blends the Strike exciter burst or colored air noise into the filter input."},

    // Bank 3: Filter 1 & Shaper
    {"filt1Model", "Selects the primary nonlinear filter topology for Filter 1."},
    {"filt1Cutoff", "Sets Filter 1 cutoff frequency or comb tuning pitch in hertz."},
    {"filt1Res", "Controls Filter 1 resonance, comb feedback, or spectral notch depth."},
    {"filt1Shape", "Morphs Filter 1 response, sine-feedback drive, or comb loop damping."},
    {"filt1EnvAmt", "Applies bipolar Filter Envelope modulation to Filter 1 cutoff."},
    {"filt1FmAmt", "Modulates Filter 1 cutoff at audio rate from Oscillator B."},
    {"driveMode", "Chooses the antiderivative nonlinear shaper placed between filter stages."},
    {"driveAmt", "Sets the saturation or wave-folding drive of the inter-stage shaper."},

    // Bank 4: Filter 2 & Routing
    {"filt2Model", "Selects the secondary nonlinear filter topology or bypasses Filter 2."},
    {"filt2Cutoff", "Sets Filter 2 cutoff frequency or comb tuning pitch in hertz."},
    {"filt2Res", "Controls Filter 2 resonance, comb feedback, or spectral notch depth."},
    {"filt2Shape", "Morphs Filter 2 response, sine-feedback drive, or comb loop damping."},
    {"filt2EnvAmt", "Applies bipolar Filter Envelope modulation to Filter 2 cutoff."},
    {"filtRouting", "Routes the oscillators and filters in series, parallel, split, or cross-feedback."},
    {"filtBalance",
     "Blends between Filter 1 and Filter 2 outputs or scales cross-feedback depth; no effect in Series."},
    {"subLevel", "Adds a clean pitch-locked sine sub oscillator beneath the dual filters."},

    // Bank 5: Amp & Filter Envelopes
    {"ampAttack", "Sets the rise time of the polyphonic amplitude envelope."},
    {"ampDecay", "Sets the decay time from peak level down to amplitude sustain."},
    {"ampSustain", "Sets the held amplitude level while a key remains down."},
    {"ampRelease", "Sets the fade-out time after a note is released."},
    {"fltAttack", "Sets the rise time of the polyphonic filter envelope."},
    {"fltDecay", "Sets the decay time from filter peak down to filter sustain."},
    {"fltSustain", "Sets the held filter envelope level while a key remains down."},
    {"fltRelease", "Sets the filter envelope fall time after note release."},

    // Bank 6: Mod Envelope & Space Mix
    {"modAttack", "Sets the rise time of the assignable polyphonic modulation envelope."},
    {"modDecay", "Sets the decay time of the assignable modulation envelope."},
    {"modSustain", "Sets the held level of the assignable modulation envelope."},
    {"modRelease", "Sets the fall time of the assignable modulation envelope after note release."},
    {"chorusMix", "Blends the three-phase stereo ensemble chorus across the stereo output."},
    {"phaserMix", "Blends the six-stage stereo allpass phaser into the output chain."},
    {"echoMix", "Blends the Hadamard-diffused stereo echo into the output chain."},
    {"outputGain", "Trims the final stereo output level in decibels."},

    // Bank 7: Deep Space & Motion Global
    {"chorusDepth", "Adjusts modulation sweep depth of the three-phase stereo ensemble chorus."},
    {"phaserRate", "Sets the sweep frequency of the six-stage stereo allpass phaser."},
    {"echoTime", "Sets the free-running stereo echo delay time in milliseconds."},
    {"echoFeedback", "Controls regeneration repeats of the Hadamard stereo echo."},
    {"echoDiffusion", "Blends eight-tap Hadamard stereo diffusion into the echo reflections."},
    {"motion", "Scales the overall modulation depth sent by all four Motion modulators."},
    {"mod1Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 1."},
    {"mod2Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 2."},

    // Voicing
    {"voiceMode", "Switches between twelve-voice polyphony, monophonic, and legato playing."},
    {"glideMode", "Chooses whether pitch glide occurs on every note or only overlapping legato notes."},
    {"glideMs", "Sets the pitch portamento glide time in milliseconds."},
    {"bendRange", "Sets the symmetric pitch-bend wheel range in semitones."},
    {"octave", "Transposes incoming MIDI notes up or down by whole octaves."},
    {"quality", "Selects real-time oversampling factor for oscillators, FM, and nonlinear filters."},

    // Setup & Calibration
    {"oscAOctave", "Transposes Oscillator A independently by whole octaves."},
    {"oscBRatioMode", "Snaps Oscillator B pitch to pure harmonic FM ratios instead of semitones."},
    {"oscBFeedback", "Feeds Oscillator B back into its own phase for warm harmonic richness."},
    {"strikeTone", "Adjusts brightness and filter center frequency of the Strike exciter."},
    {"strikeDecay", "Sets how long the Strike burst lasts in milliseconds; LFSR Air sustains and ignores it."},
    {"filt1KeyTrack", "Scales how closely Filter 1 cutoff follows played note pitch."},
    {"filt2KeyTrack", "Scales how closely Filter 2 cutoff follows played note pitch."},
    {"filtGainComp", "Preserves low-end passband weight as filter resonance increases."},
    {"velToAmp", "Controls how strongly MIDI note velocity scales voice amplitude."},
    {"velToFilt", "Controls how strongly MIDI note velocity opens Filter 1 and Filter 2."},
    {"chorusRate", "Sets the LFO sweep rate of the three-phase stereo ensemble chorus."},
    {"phaserFeedback", "Controls positive or negative regeneration around the six-stage phaser."},
    {"echoSync", "Locks stereo echo delay time to host tempo note divisions."},
    {"echoDiv", "Selects the tempo-synced note division when Echo Sync is enabled."},
    {"echoDamp", "Softens high frequencies inside the echo feedback loop."},
    {"limit", "Engages the soft protective peak limiter on the stereo master output."},
    {"ceiling", "Sets the maximum output peak ceiling of the master limiter in decibels."},
    {"touchPlay", "Lets a press on the wavetable ribbon play a note or chord; off, a drag only moves the sound."},
    {"mod3Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 3."},
    {"mod4Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 4."},

    // Motion Modulators 1..4
    {"mod1On", "Enables or mutes Motion modulator 1."},
    {"mod1Rate", "Sets the musical bar or beat cycle length of Motion modulator 1."},
    {"mod1Phase", "Offsets the starting phase of Motion modulator 1 in degrees."},
    {"mod1Depth", "Scales the output amplitude of Motion modulator 1."},
    {"mod1Shape", "Selects the curve waveform played by Motion modulator 1."},
    {"mod1Follow", "Locks Motion modulator 1 clock phase to another modulator."},
    {"mod1Ratio", "Sets the clock multiplier or divider when following another modulator."},
    {"mod1Mode", "Switches Motion modulator 1 between host sync, retrigger, envelope, and free modes."},
    {"mod1Hz", "Sets the free-running frequency of Motion modulator 1 in hertz."},
    {"mod1Sustain", "Sets the held level for Motion modulator 1 in envelope mode."},
    {"mod1Loop", "Loops the custom curve of Motion modulator 1 while a note is held."},
    {"mod1Feel", "Selects straight, triplet, or dotted timing feel for Motion modulator 1."},
    {"mod1Swing", "Applies rhythmic swing timing offset to Motion modulator 1."},

    {"mod2On", "Enables or mutes Motion modulator 2."},
    {"mod2Rate", "Sets the musical bar or beat cycle length of Motion modulator 2."},
    {"mod2Phase", "Offsets the starting phase of Motion modulator 2 in degrees."},
    {"mod2Depth", "Scales the output amplitude of Motion modulator 2."},
    {"mod2Shape", "Selects the curve waveform played by Motion modulator 2."},
    {"mod2Follow", "Locks Motion modulator 2 clock phase to another modulator."},
    {"mod2Ratio", "Sets the clock multiplier or divider when following another modulator."},
    {"mod2Mode", "Switches Motion modulator 2 between host sync, retrigger, envelope, and free modes."},
    {"mod2Hz", "Sets the free-running frequency of Motion modulator 2 in hertz."},
    {"mod2Sustain", "Sets the held level for Motion modulator 2 in envelope mode."},
    {"mod2Loop", "Loops the custom curve of Motion modulator 2 while a note is held."},
    {"mod2Feel", "Selects straight, triplet, or dotted timing feel for Motion modulator 2."},
    {"mod2Swing", "Applies rhythmic swing timing offset to Motion modulator 2."},

    {"mod3On", "Enables or mutes Motion modulator 3."},
    {"mod3Rate", "Sets the musical bar or beat cycle length of Motion modulator 3."},
    {"mod3Phase", "Offsets the starting phase of Motion modulator 3 in degrees."},
    {"mod3Depth", "Scales the output amplitude of Motion modulator 3."},
    {"mod3Shape", "Selects the curve waveform played by Motion modulator 3."},
    {"mod3Follow", "Locks Motion modulator 3 clock phase to another modulator."},
    {"mod3Ratio", "Sets the clock multiplier or divider when following another modulator."},
    {"mod3Mode", "Switches Motion modulator 3 between host sync, retrigger, envelope, and free modes."},
    {"mod3Hz", "Sets the free-running frequency of Motion modulator 3 in hertz."},
    {"mod3Sustain", "Sets the held level for Motion modulator 3 in envelope mode."},
    {"mod3Loop", "Loops the custom curve of Motion modulator 3 while a note is held."},
    {"mod3Feel", "Selects straight, triplet, or dotted timing feel for Motion modulator 3."},
    {"mod3Swing", "Applies rhythmic swing timing offset to Motion modulator 3."},

    {"mod4On", "Enables or mutes Motion modulator 4."},
    {"mod4Rate", "Sets the musical bar or beat cycle length of Motion modulator 4."},
    {"mod4Phase", "Offsets the starting phase of Motion modulator 4 in degrees."},
    {"mod4Depth", "Scales the output amplitude of Motion modulator 4."},
    {"mod4Shape", "Selects the curve waveform played by Motion modulator 4."},
    {"mod4Follow", "Locks Motion modulator 4 clock phase to another modulator."},
    {"mod4Ratio", "Sets the clock multiplier or divider when following another modulator."},
    {"mod4Mode", "Switches Motion modulator 4 between host sync, retrigger, envelope, and free modes."},
    {"mod4Hz", "Sets the free-running frequency of Motion modulator 4 in hertz."},
    {"mod4Sustain", "Sets the held level for Motion modulator 4 in envelope mode."},
    {"mod4Loop", "Loops the custom curve of Motion modulator 4 while a note is held."},
    {"mod4Feel", "Selects straight, triplet, or dotted timing feel for Motion modulator 4."},
    {"mod4Swing", "Applies rhythmic swing timing offset to Motion modulator 4."},
    {"oscABank", "Switches Osc A between the Original and Contrast versions of each wavetable family."},
    {"refPitch", "Sets the A4 concert reference pitch in hertz (415 to 466 Hz, default 440 Hz)."},
}};

} // namespace hl
