<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="brand/logo/tract-form-logotype-on-dark.svg">
    <img src="brand/logo/tract-form-logotype-on-light.svg" alt="Tract Form" width="420">
  </picture>
</p>

A monophonic bass synthesizer for neurofunk drum & bass, by Human Being Audio. [Downloads and installation instructions](https://humanbeingaudio.com/plugins/tract-form).

![Tract Form's interface](press/screenshots/tract-form-interface.png)

One master sine drives everything. It phase-modulates two detuned reese voices,
and it also becomes a clean, mono, phase-locked sub that bypasses all processing.
The growl can be as violent as you like and the sub never moves.

VST3 and standalone on macOS, Windows x64 and Ubuntu 26.04 x86_64. Audio Unit on macOS.

On Ubuntu, the editor uses Vulkan through the desktop graphics driver. The studio’s Ubuntu test environment uses Mesa’s Vulkan driver.

## What it does

- **Master sine** sets the pitch, phase-modulates both reese voices and becomes the sub.
- **Reese A and B** each play eight models — Sine, Saw, Pulse, phase distortion (PD), seven-saw Hyper, or formant-shaping FM (`FS All`, `FS Odd`, `FS Res`) — stacked up to seven deep, with pre-shaper Reese Cross-Mix, Cross-FM / Ring-Mod, detune, ratio, phase offset and a pitch-tracked feedback loop.
- **Tract** morphs a five-formant filter between two vowels or scrubs seven articulatory formant-sequence (FSeq) trajectories, plus formant-tracked unvoiced breath (switchable Pre or Post fold).
- **Dual Filter** follows the note across sixteen models (Clean, Ladder, Sallen-Key, Low-pass, Notch, Post-P1, LP 24, HP 12, BP 12, BP 24, Peak, Allpass, Vowel, Stagger 5, Comb+, Comb−, plus FreqShift on Filter 2) wired in Serial, Parallel, Inter-Fold or Split.
- **Sculpt & Air** pairs six pitch-tracked bands (`Bell`, `Phaser`, `Comb`, or 12-stage all-pass `Disperse`) with an oversampled high-shelf `Air` presence band.
- **Fold & 4× ADAA1 Growl Stage** pairs an oversampled ADAA2 wavefolder with a 4× HIIR ADAA1 growl clipper for clean, alias-free rolling harmonics.
- **Mid/side** keeps everything below the crossover mono.
- **Modulation & MIDI expression**: six modulators (`Sync`, `Retrig`, `Envelope`, BPM-independent `Free` and note-retriggered `Free R`; nine shapes, a curve you draw among them, with about ninety factory shapes in banks and your own; lengths from 32 bars to 1/32, straight, dotted or triplet, a `Speed` that steps from `÷4` to `×4` and stays in sync, swing and phase; any can `Follow` another at `÷4..×4`), velocity, note, `CC1`, aftertouch, `CC74`, a per-note random and eight macros route across a 48-slot matrix, each route with its own response curve and `Via` scaling. Every control draws the reach of the routes that move it, and `CC121` and RPN `00 00` pitch-bend range are honoured.
- **Resample & A/B workflow** renders four bars offline at 16× and hands you the WAV to drag into your session, alongside 64-step Undo/Redo (`⌘Z` / `⌘⇧Z`) and A/B Compare.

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
