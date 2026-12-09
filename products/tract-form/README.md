<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="brand/logo/tract-form-logotype-on-dark.svg">
    <img src="brand/logo/tract-form-logotype-on-light.svg" alt="Tract Form" width="420">
  </picture>
</p>

A monophonic rolling bass and vocal-tract synthesizer for drum & bass, by Human Being Audio. [Downloads and installation instructions](https://humanbeingaudio.com/plugins/tract-form).

![Tract Form's interface](press/screenshots/tract-form-interface.png)

Two full-range bass voices, a zero-hollowing physical vocal tract with an expressive 2D X/Y field, keytracked dual filters and a stereo Dimension chorus sit over a phase-locked mono sub. Blend seamlessly from a cohesive fused bass body to a split sub that bypasses all processing so the growl can be as violent as you like while the low end stays put.

VST3, CLAP and standalone on macOS, Windows x64 and Ubuntu 26.04 x86_64. Audio Unit on macOS.

On Ubuntu, the editor uses Vulkan through the desktop graphics driver. The studio’s Ubuntu test environment uses Mesa’s Vulkan driver.

## What it does

- **Playable bass voices**: two oscillators — each playing eight models (`Saw`, `Glottal`, `Tri`, `Pulse`, seven-saw `Hyper`, `Sine`, `Soft PD` and `Formant`), stacked up to seven deep — with detune, ratio, phase offset, pitch drift, pre-shaper Reese Cross-Mix, Cross-FM / Ring-Mod and an optional pitch-tracked feedback loop, shaped by playable **Amp ADSR** and **Env 2 Filter/Tract ADSR** envelopes plus curved **Legato / Portamento**.
- **Physical vocal tract & 2D X/Y field**: three zero-hollowing acoustic modes — 10-section physical Kelly-Lochbaum `Tube`, 4-stage cascaded all-pole `Formant` and 6-pole polar-morphed `Cavity` — driven by customizable `Vowel A` / `Vowel B` anchors, an interactive 2D `Morph X` / `Morph Y` Vocal Field (also exposed as loop-free `Pad X` and `Pad Y` modulation sources) and formant-tracked unvoiced breath, switchable Pre or Post Fold.
- **Color, Dual Filter & Sculpt**: eleven anti-aliased wave shapers (`Tube`, `Fold`, `Sine`, `West Fold`, `Clip`, `Parabolic`, `Asym 7:1`, `Asym 4:1`, `Digital Wrap`, `Rectifier`, `Soft Bounce`), two sixteen-model keytracked Hz filters (`28 Hz–18 kHz`, plus `FreqShift` on Filter 2) wired in `Serial`, `Parallel`, `Inter-Fold` or `Split`, six pitch-tracked Sculpt bands (`Bell`, `Phaser`, `Comb` or 12-stage all-pass `Disperse`), an oversampled high-shelf `Air` band and a four-phase `Dimension` stereo chorus strictly above the Mono Below crossover.
- **Fused or split phase-locked sub**: blend continuously from a cohesive fused sub (`Sub bypass 0%`) to an isolated phase-locked sub bus (`100%`) with `-1 oct` Sub Octave, Warmth harmonics, phase `Fit` and a 4× HIIR ADAA1 growl stage with headroom reserved under the sub.
- **Modulation & MIDI expression**: six Motion modulators (`Sync`, `Retrig`, `Envelope`, BPM-independent `Free` and note-retriggered `Free R`; nine shapes, a curve you draw among them, with factory shapes in banks and your own; lengths from 32 bars to 1/32, straight, dotted or triplet, `Speed` from `÷4` to `×4`, swing, phase and `Follow` at `÷4..×4`), Env 2, `Pad X`, `Pad Y`, velocity, note, `CC1`, aftertouch, `CC74`, a per-note random and eight macros route to 101 destinations across a 48-slot matrix, each route with its own response curve and `Via` scaling. Every control draws the reach of the routes that move it, MIDI CC Learn binds external controllers to any automatable parameter, and `CC121` and RPN `00 00` pitch-bend range are honoured.
- **Resample, Mutate & A/B workflow**: 58 factory presets, one-click `Mutate` variations with level-matched undo, `ON RENDER` offline oversampling quality, 16× four-bar WAV bounce to drag straight into your session, 64-step Undo/Redo (`⌘Z` / `⌘⇧Z`) and A/B Compare.

## Install and release

The [studio downloads page](https://humanbeingaudio.com/plugins/tract-form) lists the Mac PKG, Windows x64 installer and Ubuntu 26.04 x86_64 archive. See the [studio release guide](../../factory/release/README.md) for packaging, signing and verification.

## Building

Start with the [studio build instructions](../../README.md#first-build) for the native toolchain on macOS, Windows or Ubuntu. From this product directory, configure, build and test with one preset.

```sh
cmake --workflow --preset check
```

For an incremental build, use `cmake --build --preset dev` and `ctest --preset dev`. For work on the sound alone, the `engine` preset builds and tests the DSP without JUCE or Visage. On macOS, `tools/scripts/install.sh` explicitly replaces the user-local VST3 and Audio Unit with the development build. For a distributable installer, follow the [studio release guide](../../factory/release/README.md).

Logos, the app icon and usage rules are in [brand/](brand); screenshots, a fact
sheet and ready-to-use copy are in [press/](press).

The tests in [tests/](tests) hold the design's rules; the 2.0 design document they came from is
[on GitHub at its last revision](https://github.com/human-being-audio/human-being-audio/blob/dcdb0ea9d67315c5239e4313fc5d2b4fc9f535a3/products/tract-form/docs/superpowers/specs/2026-11-15-tract-form-design.md).
[AGENTS.md](AGENTS.md) describes the layout and how to check work by measurement.

## Licence

AGPL-3.0-or-later. See [LICENSE](LICENSE).
