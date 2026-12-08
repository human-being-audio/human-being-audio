# Tract Form fact sheet

| | |
|---|---|
| **Product** | Tract Form |
| **Maker** | Human Being Audio |
| **What it is** | A monophonic bass synthesizer for neurofunk and drum & bass |
| **Status** | 3.0 |
| **Formats** | VST3, Audio Unit, Standalone |
| **Platform** | macOS 12 or later (universal), Windows x64, Ubuntu 26.04 x86_64 |
| **Licence** | Open source, AGPL-3.0-or-later |
| **Source** | <https://github.com/human-being-audio/human-being-audio/tree/main/products/tract-form> |

## The idea

One master sine drives everything. It phase-modulates two reese voices, and it
also becomes a clean, mono sub that bypasses all processing. The growl has its
own ceiling under the sub, so however hard it is driven, the sub does not move.

## What is in it

- **Master sine**: sets the pitch, modulates both voices and becomes the sub.
- **Two reese voices**: each plays Sine, Saw, Pulse, resonant phase distortion,
  seven-saw Hyper or Formant-Shaping FM (`FS All`, `FS Odd`, `FS Res`), stacked
  up to seven deep, with detune, ratio, phase, phase modulation, pre-shaper
  Reese Cross-Mix, bipolar Cross-FM / Ring-Mod, and a feedback loop timed in
  cycles of the note.
- **Beat lock**: the two voices beat exactly once per note division, so a reese
  rolls in time with the track.
- **Tract**: a five-formant filter that morphs between two of six vowels or
  scrubs seven articulatory formant-sequence (`FSeq`) trajectories, with
  formant-tracked unvoiced breath.
- **Fold**: eleven wave shapers (Fold, Sine, Tube, West Fold, Clip, Parabolic,
  Asym 7:1, Asym 4:1, Digital Wrap, Rectifier, Soft Bounce) with drive and
  asymmetry, anti-aliased.
- **Dual Filter**: two pitch-tracked sixteen-model filters (Clean, Ladder,
  Sallen-Key, Low-pass, Notch, Post-P1, LP 24, HP 12, BP 12/24, Peak, Allpass,
  Vowel, Stagger 5, Comb+, Comb−, plus FreqShift on Filter 2) routed in Serial,
  Parallel, Inter-Fold (with second-stage tube saturation) or crossover Split.
- **Weight**: how far the spectrum leans to the bottom.
- **Sculpt & Air**: up to six harmonic bands in Bell, Phaser, Comb or
  twelve-stage all-pass Phase Disperse, plus an oversampled pitch-tracked
  Butterworth Air high-shelf.
- **Fit**: rotates the sub against the growl so the two waveforms interleave.
- **Mid/side**: everything below the crossover is mono.
- **Modulation**: six modulators (Sync, Retrig, Envelope, Free, Free R), each
  playing one of nine shapes or a curve you draw, or following another at a ratio
  of its rate; with velocity, note, mod wheel, aftertouch, CC74, random and the
  eight macros, routed to 87 destinations through a 48-slot matrix, each route
  with its own response curve and Via scaling.
- **Eight macros**, written for each preset and named for what they do there; route
  them to anything. They are the plugin's first eight parameters, so a controller
  maps them first.
- **Resample**: renders four bars offline at 16× oversampling to a WAV file.
- **58 factory presets** in six categories: Reese, Neuro, Talk, Sub, Motion,
  Pluck & Stab.

## Specifications

| | |
|---|---|
| Voices | 1 (monophonic, last-note priority, glide) |
| Oversampling | 2×, 4× or 8× live; 16× for Resample |
| Latency | 108 samples at 48 kHz (2× and 4×; 107 at 8×), reported to the host |
| Parameters | 172, of which 63 can be automated |
| Sub stability | The sub band varies by under 0.25 dB while every modulator moves its default target at full depth |
| Processor use | About 6% of one core at 4× on an Apple M4 Max |
| Interface | One resizable screen, drawn entirely as vectors |

Figures are measurements from the project's own test suite at 2.0, except processor use, last
measured at the 0.2 beta.

## Built with

JUCE 9, Visage, HIIR, Catch2 and nlohmann/json. The interface is set in Inter
(SIL Open Font License).
