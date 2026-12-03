# Strike Body

**Phase-locked neuro snare, clap, rim, tom, metal and modal percussion synthesizer** — built by **Human Being Audio** with JUCE 9 and Visage 1.0 (VST3, AU, Standalone). Kicks are its pair Datum's.

## Highlights

- **Three phase-locked layers**
  1. **Body:** a start phase (`0°–360°`) with a 0.2 ms anti-click attack, a curved pitch drop (Drop Time is where the drop has fallen to 1/1000 of its depth; Drop Curve shapes the way there — 50% an exponential, lower holding the pitch up and falling late, higher snapping down early and settling), 4 waveforms (`Pure Sine`, `Warm 909`, `Tri-Punch`, `Sub-Square`) and phase-modulation FM.
  2. **24-mode modal shell:** 6 geometries (`Snare Shell`, `Kirchhoff Plate`, `Drumhead`, `Metallic Bar`, `Hollow Pipe`, `Glass Bell`), 6 mallets (`Wood Stick`, `Hard Felt`, `Metal Hammer`, `Rim Flam`, `Skin Thump`, `Laser Snap`), tension bend, strike position, stretch, high damping, stereo spread, and `±5 ms` smoothed alignment with polarity.
  3. **Wire and click:** a band-passed click plus `Snare Wire` / `Crushed Metal` / `Air Sizzle` beds ducked by the transient, sympathetic buzz, stereo width and Humanize (bit-exact at `0%`).
- **Times are times:** every decay (Body, Shell, Wire) is its time to fall 60 dB; Duck Time is the duck's recovery to within 0.1%.
- **Punch bus:** a 16-stage (8 matched pairs) series all-pass disperser (flat magnitude), Scoop (`380 Hz` bell and `6.2 kHz` shelf, opposite ways), a 4-line Hadamard room, an ADAA2 shaper with 11 models oversampled at the Quality factor (`2×`, `4×`, `8×`, run at every host rate), mono below 120 Hz (LR4), a 22 Hz DC blocker, Output (the level into the limiter), and a look-ahead limiter aiming 0.05 dB under a −0.35 dBFS ceiling on its 4×-oversampled peak estimate (Limiter off: a soft guard from −0.35 dBFS up to +1.9 dBFS).
- **Modulation:** 8 macros (host parameters 1–8), Punch / Tight / Metal / Smack performance parameters (each moves a fixed set of parameters, listed in `core/include/sb/performance.h`), a 16-slot matrix with a response map per route, two one-shot drawn envelopes restarted by every hit, an LFO (synced, retriggered or free), velocity, note and a random value per hit. Each destination is read when the engine reads it: at the hit (the shell's modes, strike position, start phase, decays), every sample (pitch, drop, FM, levels, click and wire tone), or every block (the punch bus, alignment, output).
- **Realtime safe:** no allocation, locks or system calls on the audio path; compiles under Clang `-Wfunction-effects -Werror=function-effects` (`[[clang::nonblocking]]`).
- **Workflow:** a 40 ms latency-compensated transient microscope, Auto-Align (one undo step), 5 starting points (Snare, Clap, Metal, Tom, Perc), Mutate, per-layer mute and solo, Undo/Redo and A/B, and a sample-0 key-tagged `.wav` bounce and drag.
- **22 factory presets** across `Snare`, `Clap & Slap`, `Metallic`, `Toms` and `FX & Hats`, each with its own eight macros (Bright, Pitch, Snap, Rattle, Room…; written by `tools/assign_macros.py`, audited with the studio's macro audit).

## MIDI Modes

Note names use C4 = MIDI 60 (as the HUD and bounce filenames do).

- **Kit (default):** `C2 (36)` = Main, `C#2 (37)` = Ghost, `D2 (38)` = Rim, `D#2 (39)` / `E2 (40)` = Roll (mirrored per octave; every other key plays Main). A Main hit below 36% velocity plays as Ghost.
- **Chromatic:** `C4 (60)` plays nominal `Body Hz`; all other keys track pitch chromatically.
- **Choke:** `Split Sub` (default: a new hit chokes only the body of the ringing ones, letting their shells ring), `Poly 4`, or `Mono`.

## Rendering

```bash
build/engine/tools/sb-render --preset "presets/01 Neuro Crack 185Hz.json" --out hit.wav [--phrase oneshot|groove] [--align]
```

`oneshot` is one Main hit, 2.0 s from its first sample at 8×; `groove` is two bars at 172 BPM at 4×. Both are a fixed
length, start at the hit and are not normalised; macros, routes and curves play as the preset has them.

## Build & Test

```bash
cd products/strike-body

# Fast engine-only loop (no JUCE/Visage):
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset engine
ctest --preset engine --output-on-failure

# Full plugin build (VST3, AU, Standalone, UI snapshot, CLI renderer & all tests):
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev --output-on-failure
```

## License

AGPL-3.0-or-later — see [LICENSE](LICENSE).
