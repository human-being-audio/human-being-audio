// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One-sentence plain-English help strings for every Tract Form parameter (manual, hover tips, screen readers).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace tf {

inline constexpr std::array<hba::core::ParamHelp, 151> kParamHelp{{
    // Bank 0: Macros
    {"macro1", "Drives the first programmable performance macro across its matrix routes."},
    {"macro2", "Drives the second programmable performance macro across its matrix routes."},
    {"macro3", "Drives the third programmable performance macro across its matrix routes."},
    {"macro4", "Drives the fourth programmable performance macro across its matrix routes."},
    {"macro5", "Drives the fifth programmable performance macro across its matrix routes."},
    {"macro6", "Drives the sixth programmable performance macro across its matrix routes."},
    {"macro7", "Drives the seventh programmable performance macro across its matrix routes."},
    {"macro8", "Drives the eighth programmable performance macro across its matrix routes."},

    // Articulation and spectral colour
    {"jaw", "Open the mouth to raise the first formant."},
    {"tongue", "Move the tongue forward to raise the second formant."},
    {"throat", "Shorten the vocal tract to shift all eight formants up without changing pitch."},
    {"focus", "Narrow the formant bands around each centre."},
    {"breath", "Blend the unvoiced noise operators into the sung tone."},
    {"friction", "Shift the colour of the unvoiced operators towards a brighter hiss."},
    {"algorithm", "Morph the modulation links between the eight pairs of operators."},
    {"index", "Increase the frequency modulation from the noise operators."},
    {"buzz", "Add the glottal source underneath the resonant peaks."},
    {"air", "Lift the high formants above the body of the voice."},
    {"width", "Spread the upper bands in stereo."},
    {"attackNoise", "Add a brief unvoiced burst at the start of each articulation."},
    {"metal", "Pull the formants towards a metallic colour."},
    {"vibrato", "Fade in up to 55 cents of pitch vibrato after each attack."},
    {"sequence", "Move from the manual mouth position to the drawn articulation."},
    {"follow", "Follow the incoming sidechain articulation and level."},
    {"seqPhase", "Offset the start of the articulation within the phrase."},

    // Bank 3: Filter 1 & Shaper
    {"filt1Model", "Selects the primary nonlinear filter topology for Filter 1."},
    {"filt1Cutoff", "Sets Filter 1 cutoff frequency or comb tuning pitch in hertz."},
    {"filt1Res", "Controls Filter 1 resonance, comb feedback, or spectral notch depth."},
    {"filt1Shape", "Morphs Filter 1 response, sine-feedback drive, or comb loop damping."},
    {"filt1EnvAmt", "Applies bipolar Filter Envelope modulation to Filter 1 cutoff."},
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
    {"subLevel", "Adds a clean fundamental at the played pitch after both filters."},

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
    {"quality", "Selects real-time oversampling factor for the nonlinear signal path."},

    // Setup & Calibration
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
    {"touchPlay", "Play a note or chord while dragging the formant display."},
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

    {"seqLength", "Set the phrase duration in musical time, with four quarter notes per bar."},
    {"seqMode", "Lock to host time, restart at each note or play once and hold the last frame."},
    {"op{n}Center", "Transpose this pair's centre relative to its moving formant."},
    {"op{n}Bandwidth", "Set the width of this formant in hertz before Focus."},
    {"op{n}Skirt", "Shape the slope of this peak beyond its central band."},
    {"op{n}Voiced", "Set the harmonic carrier level of this pair."},
    {"op{n}Noise", "Set the unvoiced operator level of this pair."},
    {"patternMode", "Play the last key as a sequence or walk through held notes in rising, falling or pendulum order."},
    {"patternRate", "Set one step's duration at the host tempo, with T for triplets."},
    {"patternLength", "Loop the first one to sixteen steps."},
    {"patternGate", "Set how much of each step the note stays held before the envelope releases."},
    {"patternSwing", "Delay alternate steps while keeping each pair the same length."},
    {"step{n}Pitch", "Transpose the selected key by up to two octaves in semitone steps."},
    {"step{n}Velocity", "Scale the played velocity on this step, with zero for a rest."},
}};

} // namespace tf
