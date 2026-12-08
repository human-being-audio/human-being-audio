# Tract Form fact sheet

| | |
|---|---|
| **Product** | Tract Form |
| **Maker** | Human Being Audio |
| **What it is** | A monophonic rolling bass and physical vocal-tract synthesizer |
| **Status** | 3.0 |
| **Formats** | VST3, Audio Unit, CLAP, Standalone |
| **Platform** | macOS 12 or later (universal), Windows x64, Ubuntu 26.04 x86_64 |
| **Licence** | Open source, AGPL-3.0-or-later |
| **Source** | <https://github.com/human-being-audio/human-being-audio/tree/main/products/tract-form> |

## The idea

Deep, rolling bass with real keyboard playability and organic vocal-tract movement
that never hollows out the low end. Full-range dual oscillators, a 10-section
physical vocal tube, warm anti-aliased saturation, keytracked Hz dual filters and
a Dimension stereo chorus stay phase-locked over a rock-solid mono sub.

## What is in it

- **Playable envelopes & legato**: snappy **Amp ADSR**, dedicated **Env 2**
  (Filter & Tract ADSR with velocity scaling), pitch punch, curved **Legato /
  Portamento** and **Beat lock** so voices beat in exact musical divisions.
- **Two bass voices**: each plays Saw, Glottal, Tri, Pulse, Sine, Soft PD,
  seven-saw Hyper or Formant, stacked up to seven deep, with independent organic
  Drift, detune, ratio, phase, optional master-sine PM, pre-shaper Reese
  Cross-Mix, bipolar Cross-FM / Ring-Mod and pitch-tuned feedback.
- **Physical Vocal Tract & Hero X/Y Field**: three zero-hollowing modes —
  10-section Kelly-Lochbaum **Tube**, 4-stage cascaded all-pole **Formant**, and
  6-pole polar **Cavity** — locked strictly flat at sub bass, swept smoothly from
  the Hero Stage 2D X/Y pad (`Morph X` / `Morph Y`, also exposed as `Pad X` and
  `Pad Y` matrix sources) with customizable `Vowel A` / `Vowel B` endpoints and
  formant-tracked unvoiced Breath.
- **Fold**: eleven anti-aliased wave shapers (Fold, Sine, Tube, West Fold, Clip,
  Parabolic, Asym 7:1, Asym 4:1, Digital Wrap, Rectifier, Soft Bounce) with drive,
  asymmetry, warp and low-end Weight tilt.
- **Dual Hz Filter**: two keytracked sixteen-model filters (`28 Hz–18 kHz`: Clean,
  Ladder, Sallen-Key, Low-pass, Notch, Post-P1, LP 24, HP 12, BP 12/24, Peak,
  Allpass, Vowel, Stagger 5, Comb+, Comb−, plus FreqShift on Filter 2) routed in
  Serial, Parallel, Inter-Fold or crossover Split.
- **Sculpt, Air & Dimension Chorus**: up to six pitch-tracked harmonic bands in
  Bell, Phaser, Comb or twelve-stage all-pass Disperse, an oversampled Air
  high-shelf, and a four-phase Dimension stereo chorus strictly above the Mono
  Below crossover.
- **Fused or Split Sub**: phase-locked mono sub with `-1 oct` option, warmth
  harmonics, phase Fit and continuous **Sub bypass** (`0%` fused cohesive body
  to `100%` isolated split-sub bus).
- **Mid/side & ceiling**: surgical `-48 dB/oct` Mono Below crossover (`60–250 Hz`),
  three-band Squash and look-ahead true-peak ceiling limiter.
- **Modulation**: six Motion modulators (Sync, Retrig, Envelope, Free, Free R)
  with drawn shapes and musical timing, Env 2, Pad X, Pad Y, velocity, note,
  wheel, aftertouch, CC74, per-note random and eight macros routed to 101
  destinations through a 48-slot matrix, each route with its own response curve
  and Via scaling.
- **Resample**: renders four bars offline at 16× oversampling to a WAV file.
- **58 factory presets** in six categories: Rollers, Classic, Vocal, Reese, Sub,
  Pluck & Stab.

## Specifications

| | |
|---|---|
| Voices | 1 (monophonic, last-note priority, curved legato glide) |
| Oversampling | 2×, 4× or 8× live; 16× for Resample |
| Latency | 108 samples at 48 kHz (2× and 4×; 107 at 8×), reported to the host |
| Parameters | 187, of which 62 can be automated |
| Sub stability | The sub band varies by under 0.5 dB while every modulator moves its default target at full depth |
| Processor use | About 6% of one core at 4× on an Apple M4 Max |
| Interface | One resizable screen, drawn entirely as vectors |

Figures are measurements from the project's own test suite at 3.0, except processor use, last
measured on Apple silicon.

## Built with

JUCE 9, Visage, HIIR, Catch2 and nlohmann/json. The interface is set in Inter
(SIL Open Font License).
