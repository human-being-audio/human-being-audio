// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One-sentence plain-English help strings for every Vitrelith parameter (manual, hover tips, screen readers).
#pragma once

#include <hba/core/param_help.h>

#include <array>

namespace vt {

inline constexpr std::array<hba::core::ParamHelp, 148> kParamHelp{{
    // Bank 0: Macros
    {"macro1", "Drives the first programmable performance macro across its matrix routes."},
    {"macro2", "Drives the second programmable performance macro across its matrix routes."},
    {"macro3", "Drives the third programmable performance macro across its matrix routes."},
    {"macro4", "Drives the fourth programmable performance macro across its matrix routes."},
    {"macro5", "Drives the fifth programmable performance macro across its matrix routes."},
    {"macro6", "Drives the sixth programmable performance macro across its matrix routes."},
    {"macro7", "Drives the seventh programmable performance macro across its matrix routes."},
    {"macro8", "Drives the eighth programmable performance macro across its matrix routes."},

    // Bank 1: Exciter A
    {"excModel", "Selects the physical excitation mode driving the waveguide and modal resonators."},
    {"excForce", "Sets strike energy, bow velocity, or air pressure fed into the acoustic resonators."},
    {"excPos", "Places the strike or bow point along the string or bore, sculpting comb harmonic nulls."},
    {"excHardness", "Controls mallet stiffness, pick sharpness, and high-frequency attack brilliance."},
    {"excNoiseAmt", "Blends formant-shaped unvoiced air and friction noise into the excitation signal."},
    {"excNoiseFreq", "Tunes the center frequency of the unvoiced spectral noise resonator in hertz."},
    {"excNoiseSkirt", "Tightens the unvoiced noise formant skirt from broad breath to focused metallic scrape."},
    {"excLevel", "Adjusts overall Exciter A injection gain into the dual resonator stage."},

    // Bank 2: Exciter B & Sub Anchor
    {"vpmMode", "Selects variable phase modulation, harmonic feedback oscillator, ring sync, or cross phase."},
    {"vpmRatio", "Tunes the VPM modulator in locked harmonic ratios or free semitones."},
    {"vpmIndex", "Sets phase modulation depth or hard-sync harmonic edge intensity."},
    {"vpmFeedback", "Feeds the VPM carrier back into its own phase or resonant delay loop for bite."},
    {"vpmShape", "Applies continuous wavefolding and asymmetric shaping directly to the VPM carrier."},
    {"vpmToRes", "Injects the VPM oscillator into the waveguide and modal resonators as a tonal driver."},
    {"vpmDirect", "Blends the VPM oscillator directly past the resonators for crisp harmonic weight."},
    {"subLevel", "Adds a clean pitch-locked sub-octave oscillator bypassing resonator inharmonicity."},

    // Bank 3: Waveguide Resonator
    {"wgModel", "Selects plucked string, bowed string, open bore, brass lip, single reed, or metal tube."},
    {"wgDecay", "Sets the pitch-compensated ring decay time of the dispersive waveguide in seconds."},
    {"wgDamp", "Controls frequency-dependent high-frequency absorption inside the waveguide loop."},
    {"wgDispersion", "Adds cascaded allpass stiffness dispersion with compensated fundamental tuning."},
    {"wgNonlin", "Drives passive zero-phase nonlinear reflection, bow stick-slip, lip valve buzz, or reed closure."},
    {"wgCoupling",
     "Controls bidirectional scattering polarity and strength between waveguide and modal body, in Coupled routing."},
    {"wgLevel", "Adjusts the output balance of the dispersive waveguide resonator."},
    {"resRouting", "Routes the waveguide and modal body in series, parallel, coupled scattering, or split."},

    // Bank 4: Modal Body & Morph
    {"bodyMaterial", "Selects one of eight physical eigenmode geometries for the sixteen-mode resonant body."},
    {"bodyMorph", "Interpolates modal frequencies and amplitudes smoothly toward the next body geometry."},
    {"bodyInharm", "Compresses or stretches upper modal partials around the fundamental frequency."},
    {"bodyDecay", "Sets the decay time of the sixteen-mode resonant body in seconds."},
    {"bodyTilt", "Tilts modal partial brightness and frequency-dependent damping across the sixteen modes."},
    {"bodyTune", "Offsets the resonant modal body tuning relative to played note pitch in semitones."},
    {"bodyLevel", "Adjusts the output balance of the sixteen-mode resonant body."},
    {"morph", "Sweeps physical stiffness, material morph, excitation bite, and formant geometry together."},

    // Bank 5: Formant Skirt & Post-Filter
    {"formantMix", "Blends the three-band resonant formant skirt cavity across the resonator output."},
    {"formantVowel", "Sweeps the three formant peaks smoothly across vowel, metallic, and hollow resonances."},
    {"formantShift", "Shifts all three formant resonance frequencies up or down together in semitones."},
    {"formantSkirt", "Sharpens the formant filter bandwidth and skirt roll-off for focused vocal resonance."},
    {"filtModel", "Selects the nonlinear sculpt filter topology following the formant cavity."},
    {"filtCutoff", "Sets the cutoff or center frequency of the post-resonator sculpt filter in hertz."},
    {"filtRes", "Adjusts resonant peaking of the post-resonator sculpt filter."},
    {"filtDrive", "Applies antiderivative stage saturation, or morphs continuously across LP, BP, and HP in Morph 12."},

    // Bank 6: Envelopes
    {"ampAttack", "Sets the rise time of the polyphonic amplitude envelope in milliseconds."},
    {"ampDecay", "Sets the fall time from amplitude peak down to sustain in milliseconds."},
    {"ampSustain", "Sets the held level of the amplitude envelope while a key remains pressed."},
    {"ampRelease", "Sets the fade-out duration of the amplitude envelope after note release."},
    {"modEnvAttack", "Sets the rise time of the assignable modulation and filter envelope."},
    {"modEnvDecay", "Sets the decay time of the assignable modulation and filter envelope."},
    {"modEnvSustain", "Sets the held sustain level of the assignable modulation envelope."},
    {"filtEnvAmt", "Applies bipolar modulation envelope sweep to the sculpt filter cutoff."},

    // Bank 7: Spatial Chamber & Output
    {"roomMix", "Blends six stereo early-reflection chamber taps for immediate acoustic placement."},
    {"tankMix", "Blends the diffused pitch-gliding stereo feedback tank into the output."},
    {"tankSize", "Scales the virtual acoustic chamber dimensions and diffusion delay lengths."},
    {"tankDecay", "Controls stereo feedback regeneration and tail length of the diffusion tank."},
    {"tankGlide", "Shifts pitch inside the diffusion feedback loop for shimmer or dark sub-bloom."},
    {"stereoWidth", "Expands or narrows mid-side stereo image and modal partial pan spread."},
    {"motion", "Scales the combined modulation intensity of Motion lanes and Free EG gestures."},
    {"outputGain", "Trims the final master stereo output level in decibels."},

    // Voicing
    {"voiceMode", "Switches between twelve-voice polyphony, monophonic, and legato performance."},
    {"glideMode", "Selects portamento glide on every note or only overlapping legato notes."},
    {"glideMs", "Sets the pitch portamento glide duration in milliseconds."},
    {"bendRange", "Sets the symmetric pitch-bend wheel range in semitones."},
    {"octave", "Transposes incoming MIDI note pitch up or down by whole octaves."},
    {"quality", "Selects real-time oversampling factor for nonlinear waveguide, VPM, and filter stages."},

    // Setup, Unison, Calibration & Free EG
    {"unisonVoices",
     "Stacks one, two, three, or five VPM oscillators per voice, spread in stereo; the exciter stays single."},
    {"unisonDetune", "Tunes the stacked layers of the VPM oscillator apart, by up to 32 cents either way."},
    {"excBurstMs", "Controls impulse burst duration for mallet, pick, scrape, and click exciters."},
    {"excNoiseKeyTrk", "Scales how closely the unvoiced noise formant center follows played note pitch."},
    {"vpmRatioLock", "Snaps VPM tuning to musical harmonic and metallic frequency ratios."},
    {"vpmFine", "Applies fine cent detuning to the VPM modulator for animated harmonic motion."},
    {"subOctave", "Selects one or two octaves below the fundamental for the clean sub anchor."},
    {"subWarmth", "Morphs the clean sub anchor from pure sine toward warm soft-clipped triangle."},
    {"filtKeyTrack", "Scales how closely the sculpt filter cutoff tracks played MIDI note pitch."},
    {"modEnvRelease", "Sets the release time of the modulation envelope after note release."},
    {"velToExc", "Controls how strongly note velocity scales the level of Exciter A."},
    {"velToAmp", "Controls how strongly note velocity scales polyphonic voice loudness."},
    {"tankDamp", "Softens high frequencies circulating inside the spatial diffusion tank."},
    {"tankSpin", "Sets modulation speed of the stereo diffusers inside the acoustic chamber."},
    {"morphDepth", "Scales how deeply the Morph control sweeps internal physical resonator parameters."},
    {"freeEgMode", "Selects off, one-shot, forward loop, or ping-pong playback for the four gesture lanes."},
    {"freeEgLength", "Sets the tempo-synced bar length of the four-lane Free EG gesture looper."},
    {"freeEgRate", "Multiplies or divides playback speed of the four-lane Free EG gesture looper."},
    {"limit", "Engages the soft protective sample-peak limiter at the stereo output."},
    {"ceiling", "Sets the maximum sample-peak ceiling of the master limiter in decibels."},
    {"touchPlay",
     "Enables auditioning live notes or chords when dragging the XY chamber; off defaults to XY modulation."},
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
    {"refPitch", "Sets the A4 concert reference pitch in hertz (415 to 466 Hz, default 440 Hz)."},
}};

} // namespace vt
