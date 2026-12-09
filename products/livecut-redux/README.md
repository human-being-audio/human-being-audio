# Livecut Redux

Livecut Redux, published by Human Being Audio, is a live beat slicer. Instead
of chopping audio into equal slices, it builds *phrases* out of *blocks* of
*cuts* whose length and number of repeats depend on the cutting procedure, the
way a jungle or drum & bass producer would re-edit a break. It is based on
Nick Collins' [BBCut](https://composerprogrammer.com/bbcut2.html) library for
SuperCollider.

CutProc11, WarpCut and SQPusher come from BBCut; Bounce, Rush, Loops, Grain
and Tape are peer modes in this port. Bounce cuts with triplet bounces against a
straight beat, a ratchet that climbs in semitones to close each phrase, and the
odd halftime bar; Grain scatters cuts into granular clouds; Tape varispeeds and
brakes cuts onto the grid.

This repository is a ground-up port of Remy Muller's original Livecut plugin to
[JUCE 9](https://juce.com) as a native 64-bit **VST3**, **AU**, **CLAP** and
**Standalone** app on macOS, Windows and Ubuntu, with an editor on the studio's
kit.

![Livecut Redux's editor: the phrase as it is cut across the stage, each cut a card holding the stretch of input it replays, threaded to the input below, and the CutProc11 page under it](press/screenshots/livecut-redux-interface.png)

## The stage: the phrase as it is cut

The stage draws the phrase the engine is cutting, live. Each block of cuts is a
band, named for what its procedure chose (Repeat, Stutter, Roll, Fill, Ratchet,
Rush, Loop…); each cut is a card as long as it lasts and as tall as its gain,
and inside it is the stretch of input it replays, read at its rate from where
its read begins. A block's first cut plays the input as it arrives (in ink);
its repeats replay that slice (in Livecut's light) and are threaded to the
slice they read in the input lane underneath. The playhead is the host's beat
at the sample you hear. Point at a cut and it says what it is and what it plays.

Beyond the blocks the engine has planned, the rest of the phrase is drawn as it
will cut, fainter: a forecast by the engine's own planner, with each block's
values read at its own place in the phrase. It is exact while nothing changes,
and tests hold it to what then plays.

Livecut follows the host's transport: phrases start on bar lines, reseed from
the Seed and their bar (a loop cuts the same way every pass), and stay locked
through loops, scrubbing and tempo changes. While the host is stopped, dry
audio passes through and the stage shows the first phrase as it will cut.

## Playing & capturing ideas

- **One-click 8-mode strip & stage pills**: switch between CutProc11, WarpCut,
  SQPusher, Bounce, Rush, Loops, Grain and Tape in one click (mode and seed
  changes crossfade cleanly on the next beat), reseed or step through seed
  history (`‹` / `›`), dial Grid, Bars, De-click, Mix, Play and tap/momentary
  Hold right on the stage, or tap **Mutate** in the top bar for level-checked
  variations.
- **Rolling Bar Capture**: every completed bar is captured lock-free into a
  16-bar rolling strip with 4 protected pin slots. Hover to pause incoming
  tiles, click any bar to audition it through the plugin output when stopped,
  click a tile's pin dot to keep it, drag horizontally across tiles to select a
  multi-bar span, and drag any tile, range or Quick Export pad (`1B`, `2B`,
  `4B`, `PHR`) straight into a DAW as a tempo-tagged 32-bit float WAV.
- **Play: Always** cuts whenever the host plays. **Held** cuts while Cut is
  held — press the phrase on the stage, hold any MIDI note, or automate the Cut
  parameter — and lets go on the next beat or bar. Latch keeps it cutting.
- The mod wheel (CC1), pressure and slide (CC74) are modulation sources.

## The pages

Six stations along the stage's foot open the deck (with clickable power dots on
Impact, Glitch and Resonance for one-click bypass):

- **Cut** (`Mode` / `Phrase`): `Mode` automatically displays the active mode's
  controls and forecast across all eight modes (CutProc11, WarpCut, SQPusher,
  Bounce, Rush, Loops, Grain, Tape). `Phrase` sets bar length, grid, Play
  (Always/Held), Seed, Swing, Straight and bar-level Hold.
- **Slice** (`Envelope` / `Scatter`): interactive `Slice Envelope` with
  De-click overlap crossfade (default 3 ms, zero notch), Attack, Release,
  Smooth/Tight/Linear curves, Repeat Decay, Gate, Fill Gate and Accent; plus
  `Scatter` for per-cut gain, pan and pitch bounds.
- **Impact** (`Filter` / `Drive` / `Transient`): cut-triggered Mod Envelope
  driving the 5-type Filter (including Suction and Sweep), 6 ADAA Drive shapes
  and per-cut Transient shaper.
- **Glitch** (`Crusher & Comb` / `Shift`): per-block swept bit/rate Crusher,
  Feedforward/Feedback Comb, and Ring / Frequency Shift.
- **Resonance** (`Resonator` / `Voices` / `Spectral`): four tuned voices the
  cuts strike, and the FFT spectral Freeze & Smear stage.
- **Output**: input/output transfer curve and meters, Mix, Output trim,
  safety Limiter, mono Sub Anchor, and Live vs Studio mode
  (500 ms look-ahead for Attack Align and Reverse).

## Macros, Motion and the matrix

The first eight host parameters are macros, the bank Live and Push show first,
and every factory preset ships its own eight (`tools/assign_macros.py`, audited
with the studio's macro audit). Two Motion modulators run in note values on the
host's bars (Retrig and Envelope restart at each phrase), with ninety factory
shapes and your own. A sixteen-route matrix takes the macros, the modulators,
Phrase (how far through its phrase a block starts), Random (a level drawn per
phrase, the same every pass), the wheel, pressure and slide; every route has a
response curve. A block of cuts reads its routes once, at its own start, so the
forecast reads them exactly as the engine does. At most 64 parameters are
automatable (Live's limit); a macro or a route moves the rest.

## Factory content

32 presets, each with its own eight macros. The eight Perform presets are the
2.x pad's programs (Cut, Bounce, Glitch, Suction, Filter, Tape, Loops, Rush):
what the pad's X and Y did is on their first macros.

## For developers

- `engine` preset: the core (`core/`, the parameter table, modulation,
  telemetry, presets) and the engine (`src/engine/`) with their tests, no JUCE
  or Visage. `dev` preset: everything.
- `lc-render --preset P.json --out W.wav [--bars 8] [--bpm 172]` renders a
  preset through the real plug-in (the macro audit and library prints use it).
- `lc-ui-snapshot out.png [preset.json] [focus] [tab]` renders the editor off
  screen with the real plug-in cutting a break; `lc-ui-snapshot --script
  tests/ui/scripts/pages.txt presets/jungle-break-chopper.json` drives it (the
  scripts run as tests).
- Truth tests: `tests/engine/TruthTests.cpp` (the forecast is the engine's
  plan; cut boundaries on the sample through loops, scrubbing and tempo
  changes) and `tests/ui/UiTruthTests.cpp` (the phrase the stage draws ahead is
  the phrase the plug-in then cuts).

## Building

Requirements: CMake 3.25+, Ninja and Clang: Apple Clang from Xcode on macOS,
upstream LLVM with the Visual Studio C++ tools on Windows, clang-22 on Ubuntu
26.04. The engine does not build with MSVC or GCC. The
[repository README](../../README.md) has the setup for each platform.

```sh
git clone https://github.com/human-being-audio/human-being-audio.git
cd human-being-audio/products/livecut-redux
cmake --workflow --preset check
```

The plugins end up in `build/dev/Livecut_artefacts/RelWithDebInfo/{VST3,AU,CLAP,Standalone}`,
as `Livecut Redux.vst3`, `Livecut Redux.component`, `Livecut Redux.clap` and `Livecut Redux.app`.

Useful options:

- `-DLC_INSTALL_PLUGIN=ON` installs the plugins into your user
  plug-in folders after each build.
- The `dev` preset builds for this Mac's architecture; the `release` preset
  builds the universal (`arm64;x86_64`) binary.

CI validates every build with [pluginval](https://github.com/Tracktion/pluginval)
at strictness level 10 (including Steinberg's VST3 validator) and with `auval`.

## Releases

Follow the [studio release guide](../../factory/release/README.md). Select Livecut Redux in the Studio release workflow. GitHub signs the Windows installer, signs and notarizes the Mac package, and publishes all three platforms after installed-package checks.

Before it installs, the installer
removes Livecut 0.1.0 to 1.0.0-beta.1 from `/Library/Audio/Plug-Ins` and
`/Applications`, since Livecut Redux has the same plug-in IDs and hosts would
otherwise list it twice. Anything else called Livecut, such as the original
2004 Livecut, stays.

## Credits

- **Remy Muller** (mdsp @ Smartelectronix) wrote the original Livecut
  (2003–2004).
- **Nick Collins** designed the BBCut algorithms Livecut implements.
- Livecut-GUI 0.1, a JUCE 6 fork, exposed every parameter in a GUI.
- **Sean Dearnaley** wrote Livecut Redux, this project's ground-up rewrite,
  published by **Human Being Audio**.
- The editor is set in [Inter](https://rsms.me/inter/) via the shared studio font bundle ([modules/visage-ui](../../modules/visage-ui)).

## License

Livecut Redux is free software: you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later
version. See [LICENSE](LICENSE). The original Livecut was released under the
GPL v2 or later.

Livecut Redux builds on [JUCE](https://github.com/juce-framework/JUCE), which
is dual-licensed under the AGPLv3 and a commercial JUCE licence; this project
uses it under the AGPLv3. Distributing a closed-source build would require a
commercial JUCE licence. The VST3 SDK is MIT-licensed.
