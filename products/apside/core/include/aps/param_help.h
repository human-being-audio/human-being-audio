// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One-sentence plain-English help strings for every Apside parameter (manual, hover tips, screen readers).
#pragma once

#include "aps/params.h"

#include <hba/core/param_help.h>

#include <array>

namespace aps {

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

    // Bank 1: 4D Limit-Cycle Oscillator
    {"oscSpecies", "Selects one of eight trained 4D pitch-locked driven limit-cycle oscillator species."},
    {"pinch", "Warps orbit velocity through a saddle-node constriction to focus upper harmonic formants."},
    {"bifurcate", "Drives real period-doubling sub-harmonics along the orbit's coupled shadow plane."},
    {"torus", "Detaches the shadow orbit into quasiperiodic 2-torus harmonic evolution."},
    {"catchAmt", "Launches each note outside the limit cycle for an organic 50 ms embouchure attack catch."},
    {"oscLevel", "Adjusts the 4D limit-cycle oscillator level feeding the tone filter and curved bridge."},
    {"unisonVoices", "Stacks one, two, three, or five detuned limit-cycle oscillators per voice."},
    {"unisonDetune", "Tunes stacked unison limit-cycle voices apart in cents for stereo beating."},

    // Bank 2: Neural Jawari Curved-Bridge Contact Filter
    {"jawariPress", "Lowers the curved Jawari bridge toward the vibrating waveform for unilateral contact."},
    {"jawariCurve", "Shapes the parabolic slope of the curved bridge from broad bloom to glassy grazing shimmer."},
    {"jawariYield", "Controls viscoelastic bridge compliance from rigid metal impact to soft wrapped contact."},
    {"jawariRecoil", "Adjusts bounce coupling and Q of the three-mode resonant bridge behind the contact surface."},
    {"jawariHz", "Sets the fundamental bounce resonance frequency of the three-mode Jawari bridge in hertz."},
    {"jawariSpan", "Sets the grazing contact span width along the curved Jawari bridge."},
    {"jawariDrive", "Drives the signal harder against the curved bridge before unilateral contact detection."},
    {"jawariMix", "Blends between the dry pre-bridge signal and the curved-bridge contact filter output."},

    // Bank 3: Tone Filter, Sub Anchor & Bridge Coupling
    {"toneModel", "Selects the per-voice bilinear tone filter topology before the Jawari curved bridge."},
    {"toneCutoff", "Sets the per-voice tone filter cutoff frequency in hertz."},
    {"toneRes", "Controls per-voice tone filter resonance around the cutoff frequency."},
    {"toneEnvAmt", "Applies bipolar Bridge Envelope modulation to the per-voice tone filter cutoff."},
    {"jawariEnvAmt", "Applies bipolar Bridge Envelope modulation to Jawari curved-bridge contact pressure."},
    {"subLevel", "Blends a clean phase-locked sine sub oscillator beneath the limit-cycle voice."},
    {"subOctave", "Places the phase-locked sub anchor either one octave below or at unison pitch."},
    {"jawariTilt", "Offsets left and right curved-bridge pressure and recoil resonance for stereo width."},

    // Bank 4: Amp & Bridge Envelopes
    {"ampAttack", "Sets the rise time of the polyphonic amplitude envelope."},
    {"ampDecay", "Sets the decay time from peak level down to amplitude sustain."},
    {"ampSustain", "Sets the held amplitude level while a key remains down."},
    {"ampRelease", "Sets the amplitude fade-out time after a note is released."},
    {"brgAttack", "Sets the rise time of the polyphonic bridge and tone envelope."},
    {"brgDecay", "Sets the decay time from peak down to the bridge envelope sustain level."},
    {"brgSustain", "Sets the held level of the bridge and tone envelope while a note is held."},
    {"brgRelease", "Sets the bridge and tone envelope fall time after note release."},

    // Bank 5: Mod Envelope & Output Space
    {"modAttack", "Sets the rise time of the assignable polyphonic modulation envelope."},
    {"modDecay", "Sets the decay time of the assignable polyphonic modulation envelope."},
    {"modSustain", "Sets the held level of the assignable polyphonic modulation envelope."},
    {"modRelease", "Sets the fall time of the assignable polyphonic modulation envelope after note release."},
    {"chorusMix", "Blends the three-phase stereo symphonic ensemble across the output."},
    {"echoMix", "Blends the Hadamard-diffused stereo crystal echo into the output chain."},
    {"monoBelow", "Collapses stereo energy below this Linkwitz-Riley crossover frequency to solid mono."},
    {"outputGain", "Trims the final stereo output level in decibels."},

    // Bank 6: Deep Space, Bridge Tracking & Sidechain
    {"chorusDepth", "Adjusts modulation sweep depth of the three-phase stereo ensemble."},
    {"echoTime", "Sets the free-running stereo echo delay time in milliseconds."},
    {"echoFeedback", "Controls regeneration repeats of the Hadamard stereo echo."},
    {"echoDiffusion", "Blends eight-tap Hadamard stereo diffusion into the echo reflections."},
    {"jawariKeyTrack", "Tracks the curved bridge recoil frequency to incoming MIDI note pitch."},
    {"extInput", "Feeds external sidechain audio directly onto the Jawari curved contact bridge."},
    {"subToBridge", "Routes the sub anchor through the Jawari curved bridge instead of clean-bypassing it."},
    {"unisonSpread", "Distributes stacked unison limit-cycle voices across the stereo field."},

    // Bank 7: Oscillator Octave, Expression & Motion Global
    {"oscOctave", "Transposes the 4D limit-cycle oscillator independently by whole octaves."},
    {"toneKeyTrack", "Scales how closely the per-voice tone filter cutoff follows played note pitch."},
    {"velToAmp", "Controls how strongly MIDI note velocity scales voice amplitude."},
    {"velToBridge", "Controls how strongly MIDI note velocity pushes Jawari pressure and tone cutoff."},
    {"motion", "Scales the overall modulation depth sent by all four Motion modulators."},
    {"mod1Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 1."},
    {"mod2Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 2."},
    {"echoDamp", "Softens high frequencies inside the stereo echo feedback loop."},

    // Voicing
    {"voiceMode", "Switches between twelve-voice polyphony, monophonic, and legato playing."},
    {"glideMode", "Chooses whether pitch glide occurs on every note or only overlapping legato notes."},
    {"glideMs", "Sets the pitch portamento glide time in milliseconds."},
    {"bendRange", "Sets the symmetric pitch-bend wheel range in semitones."},
    {"octave", "Transposes incoming MIDI notes up or down by whole octaves."},
    {"quality", "Selects oversampling factor for the 4D limit-cycle oscillator."},

    // Setup & Calibration
    {"chorusRate", "Sets the LFO sweep rate of the three-phase stereo ensemble."},
    {"echoSync", "Locks stereo echo delay time to host tempo note divisions."},
    {"echoDiv", "Selects the tempo-synced note division when Echo Sync is enabled."},
    {"limit", "Engages the true-peak protective limiter on the stereo master output."},
    {"ceiling", "Sets the maximum output peak ceiling of the master limiter in decibels."},
    {"touchPlay", "Lets a press on the phase portrait play a note or chord; off, a drag only shapes the sound."},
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

    {"refPitch", "Sets the A4 concert reference pitch in hertz (415 to 466 Hz, default 440 Hz)."},
}};

} // namespace aps
