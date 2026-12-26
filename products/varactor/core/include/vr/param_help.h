// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One-sentence plain-English help strings for every Varactor parameter (manual, hover tips, screen readers).
#pragma once

#include "vr/params.h"

#include <hba/core/param_help.h>

#include <array>

namespace vr {

inline constexpr std::array<hba::core::ParamHelp, kParamCount> kParamHelp{{
    // Bank 0: Macros
    {"macro1", "Drives the first programmable performance macro across its modulation routes."},
    {"macro2", "Drives the second programmable performance macro across its modulation routes."},
    {"macro3", "Drives the third programmable performance macro across its modulation routes."},
    {"macro4", "Drives the fourth programmable performance macro across its modulation routes."},
    {"macro5", "Drives the fifth programmable performance macro across its modulation routes."},
    {"macro6", "Drives the sixth programmable performance macro across its modulation routes."},
    {"macro7", "Drives the seventh programmable performance macro across its modulation routes."},
    {"macro8", "Drives the eighth programmable performance macro across its modulation routes."},

    // Bank 1: Complex Oscillator
    {"oscShape", "Selects sine, triangle, saw, pulse, or resonant feedback carrier waveform."},
    {"oscSym", "Skews carrier pulse width, triangle symmetry, or feedback comb polarity."},
    {"modRatio", "Tunes the modulation oscillator in locked harmonic ratios or free semitones."},
    {"fmIndex", "Sets thru-zero linear FM, hard-sync bend, ring depth, or cross-fold drive."},
    {"xmodMode", "Selects thru-zero FM, hard sync, ring modulation, feedback comb, or dual-fold coupling."},
    {"fbAmount", "Feeds carrier phase or resonant comb energy back into itself for harmonic grit."},
    {"modLevel", "Blends the modulation oscillator directly into the wavefolder bus beside the carrier."},
    {"subLevel", "Adds a pitch-locked sub-octave oscillator beneath the complex carrier."},

    // Bank 2: ADAA2 Wavefolder & Pre-Drive
    {"foldModel", "Selects five-cell cascade, sine fold, periodic wavewrap, asymmetric pinch, or Chebyshev folder."},
    {"foldAmount", "Drives signal amplitude into the antiderivative wavefolder to multiply harmonic pleats."},
    {"foldSym", "Injects pre-fold DC bias for rich even-harmonic asymmetry with post-fold DC blocking."},
    {"foldTone", "Tilts pre-folder spectral emphasis from warm fundamental pleats to metallic upper folds."},
    {"foldMix", "Blends the wavefolded signal against the clean complex oscillator bus."},
    {"overdrive", "Applies auto-compensated cubic overdrive inspired by classic virtual-analog wave shapers."},
    {"noiseLevel", "Blends transient-shaped bright noise into the wavefolder and low-pass gate."},
    {"unisonDetune", "Spreads pitch detuning and stereo dispersion across stacked unison voices."},

    // Bank 3: Nonlinear CdS Vactrol Low-Pass Gate
    {"lpgMode", "Selects combined LP and VCA gate, low-pass only, VCA only, or resonant vactrol ping."},
    {"lpgCutoff", "Sets the resting vactrol photocell opening frequency before strike and envelope current."},
    {"lpgStrike", "Sets LED strike current impulse into the cadmium-sulfide cell on each note or ping."},
    {"lpgDecay", "Controls the dual-exponential cadmium-sulfide dark recovery decay time in milliseconds."},
    {"lpgRes", "Adds resonant Sallen-Key bloom and woody knock inside the low-pass gate."},
    {"lpgDamp", "Increases slow photoresistor trap persistence for darker, organic vactrol tails."},
    {"lpgEnvAmt", "Applies bipolar modulation envelope current to the vactrol LED driver, in every LPG mode but Ping."},
    {"circuitRoute", "Routes low-pass gate and acid filter in series, reverse series, parallel, or split sub."},

    // Bank 4: Diode-Acid & Nord Filter
    {"acidModel", "Selects diode acid 18, bass-compensated 24, liquid 12, acid bandpass, notch morph, or bypass."},
    {"acidCutoff",
     "Sets the cutoff or center frequency of the acid sculpt filter in hertz, in every model but Bypass."},
    {"acidRes",
     "Controls resonance from liquid vocal squelch up to self-oscillating acid scream, in every model but Bypass."},
    {"acidEnvAmt", "Applies bipolar exponential envelope sweep to the acid filter cutoff, in every model but Bypass."},
    {"acidAccent", "Adds classic wow-capacitor cutoff and resonance surge on accented notes and steps."},
    {"acidDrive", "Saturates the diode ladder and input stage for gritty acid overdrive, in every model but Bypass."},
    {"acidKeytrack", "Scales how closely the acid filter cutoff follows played note pitch, in every model but Bypass."},
    {"acidMix", "Blends the acid filter output against its dry input signal, in every model but Bypass."},

    // Bank 5: Envelopes & Pitch Punch
    {"ampAttack", "Sets the rise time of the polyphonic amplitude envelope in milliseconds."},
    {"ampDecay", "Sets the fall time from amplitude peak down to sustain in milliseconds."},
    {"ampSustain", "Sets the held level of the amplitude envelope while a key stays pressed."},
    {"ampRelease", "Sets the fade-out time of the amplitude envelope after note release."},
    {"modAttack", "Sets the rise time of the assignable modulation and filter envelope."},
    {"modDecay", "Sets the decay time of the assignable modulation and filter envelope."},
    {"modSustain", "Sets the held sustain level of the assignable modulation envelope."},
    {"pitchPunch", "Applies a fast percussive pitch envelope drop or rise on each note attack."},

    // Bank 6: Polymetric Sequencer & Arpeggiator
    {"seqMode", "Switches between direct keyboard play, 32-step sequencer, arpeggiator, or locked arp."},
    {"seqRate", "Sets the tempo-synced musical step division for the sequencer and arpeggiator."},
    {"arpPattern",
     "Selects arpeggiator note ordering including up, down, random, chord, and acid leaps, in Arp and Arp+Lock."},
    {"arpOctaves", "Sets how many octaves the arpeggiator spans, in Arp and Arp+Lock, in every pattern but Chord."},
    {"seqSwing", "Delays even steps for classic hardware shuffle and techno groove swing."},
    {"seqGate", "Sets step note duration as a percentage of one sequencer step."},
    {"seqSlideTime", "Sets exponential pitch-slide glide duration between consecutive slid sequencer steps."},
    {"seqLockDepth",
     "Scales all per-step fold, cutoff, and vactrol ping parameter locks together, in Seq and Arp+Lock."},

    // Bank 7: Spatial FX & Output
    {"chorusMix", "Blends the dual-voice bucket-brigade stereo dimension chorus into the signal."},
    {"delayMix", "Blends the stereo tempo-synced or free ping-pong echo delay."},
    {"delayTime", "Selects the tempo-synced delay division or switches to free millisecond time."},
    {"delayFb", "Controls stereo delay regeneration and rhythmic echo tail length."},
    {"spaceMix", "Blends the dark diffused stereo shimmer chamber around the dry synth."},
    {"stereoWidth", "Expands or narrows the stereo image across chorus, delay, and chamber."},
    {"motion", "Scales overall modulation intensity across all four Motion lanes."},
    {"outputGain", "Trims the final master stereo output level in decibels."},

    // Voicing
    {"voiceMode", "Switches between polyphonic, shared-filter paraphonic, monophonic, and legato voicing."},
    {"glideMode", "Selects portamento pitch glide on every note or only overlapping legato notes."},
    {"glideMs", "Sets the portamento pitch glide time in milliseconds."},
    {"bendRange", "Sets the symmetric pitch-bend wheel range in semitones."},
    {"octave", "Transposes incoming MIDI notes up or down by whole octaves."},
    {"quality", "Selects real-time oversampling factor for wavefolder, FM, and acid diode stages."},

    // Setup, Calibration, Polymetry & Motion Speeds
    {"unisonVoices", "Stacks one, two, three, or five detuned complex oscillator layers per voice."},
    {"modRatioLock", "Snaps the modulation oscillator to musical harmonic and bell frequency ratios."},
    {"modFine", "Applies fine cent detuning to the modulation oscillator for slow beating."},
    {"subOctave", "Selects one or two octaves below the carrier for the sub oscillator."},
    {"modRelease", "Sets the release time of the modulation envelope after note release."},
    {"velToLpg", "Scales how strongly note velocity drives vactrol LED strike brightness."},
    {"velToAcid", "Scales how strongly note velocity opens the acid filter, in every model but Bypass."},
    {"seqPitchLen", "Sets the pitch step loop length from one to thirty-two steps, in Seq only."},
    {"seqLockLen", "Sets the loop length of locks, accents, slides, ratchets and probability, in Seq and Arp+Lock."},
    {"seqTranspose", "Transposes the active sequencer pattern up or down in semitones."},
    {"seqLatch", "Holds played notes or chords continuously for hands-free sequencer and arp play."},
    {"delayFreeMs", "Sets delay time in milliseconds when Delay Time is set to Free."},
    {"delayPingPong", "Alternates stereo delay taps across left and right channels."},
    {"spaceDecay", "Sets the dark diffused chamber tail decay time."},
    {"subMonoLock", "Folds sub-bass energy below 120 hertz to centered mono for club translation."},
    {"limit", "Engages the soft protective peak limiter at the master stereo output."},
    {"ceiling", "Sets the maximum sample-peak ceiling of the master limiter in decibels, while Limiter is on."},
    {"touchPlay", "Auditions live notes or chords when dragging the 3D manifold; off drags fold depth and FM index."},
    {"mod1Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 1."},
    {"mod2Speed", "Multiplies or divides the tempo-synced speed of Motion modulator 2."},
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
}};

} // namespace vr
