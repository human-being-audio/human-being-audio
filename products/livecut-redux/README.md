# Livecut Redux

Livecut Redux, published by Human Being Audio, is a live beat slicer. Instead
of chopping audio into equal slices, it builds *phrases* out of *blocks* of
*cuts* whose length and number of repeats depend on the cutting procedure, the
way a jungle or drum & bass producer would re-edit a break. It is based on
Nick Collins' [BBCut](https://composerprogrammer.com/bbcut2.html) library for
SuperCollider.

CutProc11, WarpCut and SQPusher come from BBCut; Bounce, Rush, Loops, Flip
and Tape are peer modes in this port. Bounce cuts with triplet bounces against a
straight beat, a ratchet that climbs in semitones to close each phrase, and the
odd halftime bar. Flip exchanges hits between beats at their original speed.
Tape repeats the start of a beat and bends the copy.

This repository is a ground-up port of Remy Muller's original Livecut plugin to
[JUCE 9](https://juce.com) as a native 64-bit **VST3**, **AU**, **CLAP** and
**Standalone** app on macOS, Windows and Ubuntu, with an editor on the studio's
kit.

![Livecut Redux's editor: the phrase as it is cut across the stage, each cut a card holding the stretch of input it replays, threaded to the input below, and the CutProc11 page under it](press/screenshots/livecut-redux-interface.png)

## Play Livecut Redux 3

Start Live's transport with a drum loop on the track. **First Response** passes
the input through until you press one of the eight pads. Slide across two pads
to trade an eighth-note loop for a roll. Release to hear the original groove.
Step forward once for **Cut Breaks** in Classic, then again for **Phrase Player**.

- **Classic** takes you straight back to the cutter. Leaving Pads releases the
  pad, clears Hold and selects Always so you hear the procedure immediately.
  Choose Held again for manual cuts.
- In **Pads**, try Hold for punches, Latch to toggle a pattern, and Once for a
  single pass. Launch and Release each have their own grid. In Always, the
  Auto pad plays between gestures. For a MIDI controller, send notes 36–43
  from a MIDI track to the track with Livecut and choose the plug-in as the
  destination. Try velocity, pressure and slide (CC74).
- Right-click a pad to select it silently. Assign its move on **Cut**, then
  click steps in the row below the pads to let the original audio through.
  Choose a length of 4, 8 or 16 steps. **Keep** protects the first beat,
  the backbeats or every beat.
- Repeats are teal, rolls gold, reverse and tape moves rose, exchanges blue
  and stretched or granular sounds violet. Follow the orange selection and
  playhead. The names and step patterns work without colour.
- **Slice** shapes the pads too. Start with De-click at 3–5 ms. Lengthen
  Release for a sustained bass note, or shorten Gate for a stab. Attack and
  Curve shape the edges. A clean transient after silence can still land on
  its first sample. A pitched or granular read that needs more history lets
  the input play until its source is available.

### Checking the grid

Use **Straight Sixteenths** on quarter-note pulses in 4/4. Locked keeps the
steps straight. Groove follows measured subdivisions in the input. Free uses
Swing and seeded Scatter. In Live, record Post FX onto a second audio track
with monitoring Off. Zoom into the recording and compare it to the source.
Check clip fades and Warp markers before adjusting compensation. A fade on
the first pulse can soften every repeat drawn from it.

If the input itself arrives consistently early or late against the host
clock, send at least four isolated quarter-note clicks through the same
chain. Check the suggested offset on **Pads → Cut** before applying it.
A positive value places cuts and captured bar boundaries later by that many
samples. The dry signal stays in place. The offset belongs to the session
and survives preset changes. Recheck after changing the chain or sample
rate. Use Reset offset to return to zero.

## Phrase Player

Choose **Phrase Player** from the factory bank. Let the transport run through four
bars. Every downbeat plays through. At seed 360, Stretch lengthens the body on
bar 1 beat 4 and bar 3 beat 2. Reply samples a recent accent for the ends of
bars 2 and 4, adding a note to the last answer.

- The left pad sets Chance and End bias. The right pad shapes the gesture you
  choose above. In the Perform preset, record both pads as macros 1–4 in Live. The engine reads
  them at each beat. Stretch sets attack protection from 6 to 60 ms and body
  length from 1× to 7×. An incoming hit ends the stretch.
- Tap a beat to pin a move with its settings. Tap again for clean and once
  more to let the seed choose. Write next pass arms the next full four bars
  while the editor is open and stores the decisions together as pins. A
  shorter arrangement loop restarts before it can record the whole pass.
- Use Recent Bars for the actual sound. Pins keep the decisions and play them
  on whatever comes in next. In Held mode, hold the input lane to cut.
- Click **Classic** or **Phrase Player** above the beat grid to switch in place.
  Your seed, effects and pins stay put. Switching back recalls
  your last mode. Leaving Phrase Player cancels an armed recording.
- When you start from a Classic preset, its macros keep their original jobs.
  The pads have separate controls. To automate them, assign a macro in
  Matrix to Player Chance, Player End Bias, Player Shape X or Player Shape Y.

## The classic stage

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
  SQPusher, Bounce, Rush, Loops, Flip and Tape in one click (mode and seed
  changes crossfade cleanly on the next beat), reseed or step through seed
  history (`‹` / `›`), dial Grid, Bars, De-click, Mix, Play and tap/momentary
  Hold right on the stage, or tap **Mutate** in the top bar for level-checked
  variations.
- **Rolling Bar Capture**: every completed bar is captured lock-free into a
  16-bar rolling strip with 4 protected pin slots. Hover to pause incoming
  tiles, click any bar to audition it through the plugin output when stopped,
  click a tile's pin dot to keep it, drag horizontally across tiles to select a
  multi-bar span, and drag a tile or range to an audio track as a tempo-tagged
  32-bit float WAV. Shift-drag a hit from its waveform into Kindred or Kymogram.
- **Quick Export** offers 1, 2, 4 or 8 bars and the phrase in Classic and Phrase
  Player. Pads offers 1, 2, 4 or 8 complete bars and **MID**. MID exports the
  last completed 4/4 bar containing pad activity as sixteenth-note steps.
  Consecutive steps on one pad become a single note. Replay through the same
  bank with Held and Hold. Use WAV for the exact sound, including expression,
  retriggers, fades and effects.
- **Play: Always** cuts whenever the host plays. **Held** cuts while Cut is
  held — press the phrase on the stage, hold any MIDI note, or automate the Cut
  parameter — and lets go on the next beat or bar. Latch keeps it cutting.
- The mod wheel (CC1), pressure and slide (CC74) are modulation sources.

## The pages

Six stations along the stage's foot open the deck (with clickable power dots on
Impact, Glitch and Resonance for one-click bypass):

- **Cut** (`Mode` / `Phrase` / `Feel`): `Mode` automatically displays the active mode's
  controls and forecast across all eight modes (CutProc11, WarpCut, SQPusher,
  Bounce, Rush, Loops, Flip, Tape). `Phrase` sets bar length, grid, Play
  (Always/Held), Seed, Straight and bar-level Hold. `Feel` has Swing,
  Groove, Humanise and Accent.
- **Slice** shows the current cut’s output peaks with a playhead and the
  envelope applied to it. Click or drag the Attack, Release and Gate rails.
  **Freeze view** holds the picture while playback continues. Edit the
  envelope over that recording, then click **Follow live** to see the result.
  Phrase Player, Flip and Splice shape edited beats only. Clean beats stay
  open. Classic rolls also have Repeat Decay, Fill Gate and Accent.
  **Scatter** shows the gain, pan and pitch bounds for classic cuts.
- **Impact** (`Filter` / `Drive` / `Transient`): cut-triggered Mod Envelope
  driving the 5-type Filter (including Suction and Sweep), 6 ADAA Drive shapes
  and per-cut Transient shaper.
- **Glitch** (`Crush + Comb` / `Shift` / `Sampler`): per-block swept bit/rate Crusher,
  Feedforward/Feedback Comb, Ring / Frequency Shift, sampler and grain effects.
- **Resonance** (`Resonator` / `Voices` / `Spectral`): four tuned voices the
  cuts strike, and the FFT spectral Freeze & Smear stage.
- **Output**: input/output transfer curve and meters, Mix, Output trim,
  safety Limiter, mono Sub Anchor, and Live vs Studio mode
  (500 ms look-ahead for Attack Align and Reverse).

## Flip and Tape

**Flip** keeps the front of the beat and swaps in earlier hits at recorded
pitch. **Pattern** selects one of five rhythms. **Reach** targets one to
four beats back. The reader plays one hit at a time, ending before another
attack in the recording. If there are no earlier hits, the input plays
through. Try **Turn the Break**, **Side Exchange** and **Kick Switch**.

**Tape** opens on Splice. **Rhythm** picks a late pickup, offbeat, syncopated
pair or roll. **Brake** bends only the repeated copies, leaving their first
24 ms untouched. The classic Tape page also offers Cycle and Stops for
continuous speed changes or a full stop. **Vinyl Brake Cut** and **Tape
Stop** recall those layouts.

In either view, **Glitch → Sampler** adds effects to the finished cuts.
Grain Mix opens the tail grains, then Sampler Mix blends in the stereo
12-bit converter. Lower Clock to darken the output. Both mixes start at zero.
Old Grain mode selections and pinned moves now play Flip. The original
grain settings remain available for the effect.

## Macros, Motion and the matrix

The first eight host parameters are macros, the bank Live and Push show first,
and every factory preset ships its own eight (`tools/assign_macros.py`).
In the Phrase Player bank the first four are the two pads' coordinates.
How much each move changes the audio depends on the pattern and the input. Two Motion modulators run in note values on the
host's bars (Retrig and Envelope restart at each phrase), with a library of
factory shapes and your own. A sixteen-route matrix takes the macros, the modulators,
Phrase (how far through its phrase a block starts), Random (a level drawn per
phrase, the same every pass), the wheel, pressure and slide; every route has a
response curve. A block of cuts reads its routes once, at its own start, so the
forecast reads them exactly as the engine does. Both Motion lanes and the
cut controls can be automated directly. Mode and Spectral remain setup choices.

## Factory content

100 factory presets include 44 Classic, 39 Pads and 17 Phrase Player sounds.
32 open in Held. Search for `manual` or `automatic`, a surface such as `Classic`,
or a move such as `Reverse`. Stepping through the editor alternates surfaces.
The original 35 host program numbers keep their order for session recall.

## For developers

- `engine` preset: the core (`core/`, the parameter table, modulation,
  telemetry, presets) and the engine (`src/engine/`) with their tests, no JUCE
  or Visage. `dev` preset: everything.
- `lc-render --preset P.json --out W.wav [--bars 8] [--bpm 172]` renders a
  preset through the real plug-in (the macro audit uses it). The library's
  prints play the engine directly, in `src/OfflineRender.cpp`.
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
26.04. The engine does not build with MSVC or GCC.
[Development](../../docs/DEVELOPMENT.md#first-build) has the setup for each
platform.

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
