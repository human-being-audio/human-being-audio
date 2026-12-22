# Pole Field

A 14-pole Z-plane morphing filterbank for neurofunk, bass sound design and break sculpting, by Human Being Audio.

Seven cascaded second-order pole-zero TPT SVF sections interpolate across 3D morph cubes in log-frequency polar coordinates so audio-rate sweeps remain strictly stable. Inter-stage ADAA saturation drives resonant peaks from inside the filterbank, an LR4 Sub Lock path preserves mono sub-bass untouched and sample-aligned, and offline 14th-order Burg LPC lets you imprint any audio file directly onto a Z-plane corner.

## What it does

- **The morph cube is the control.** Drag X and Y across the cube on the stage and Z through its depth; the response (magnitude or phase), the poles and zeros on the z-plane and every station's picture are drawn from the formulas the engine runs (`core/include/pf/response.h`), held to it by measured truth tests (`tests/engine/TruthTests.cpp`).
- **14-pole Z-plane morphing** across 11 curated 3D cubes plus the Imprint Cube (Serial, Hybrid or Parallel topology; 4P to 14P; Stereo, Mid or Side).
- **Inter-stage ADAA drive** with 11 shapers (Tube, Clip, Fold, West Fold, Sine, Parabolic, Asym 7:1, Asym 4:1, Digital Wrap, Rectifier, Soft Bounce) and `Asym`, `Before`, `Between` or `After` the filter stages, inside HIIR oversampling (2×, 4× or 8×).
- **Sub Lock** keeps the low end below `Sub split` mono and out of the filterbank through an LR4 split, with `Fit` turning its phase against the body.
- **Imprint**: 14th-order Burg LPC turns any audio file, or the last 32,768 samples that came in (0.68 s at 48 kHz), into the resonances of one of the Imprint Cube's four front corners.
- **Modulation**: four Motion modulators (tempo-synced, retriggered, one-shot or free), the envelope follower (`Env`), MIDI `Key` (glided; +100% on Freq tracks the note across the keyboard), `Bend`, `CC1` (Wheel), `CC74` (Slide) and aftertouch route to any of 44 destinations (24 host parameters, plus each Motion modulator's phase, depth, rate, sustain and swing) through a 32-slot matrix, each route with its own response curve. Key, Bend, Wheel, Slide and aftertouch are routed by default, as visible matrix rows.
- **Eight macros per preset** (host parameters 1–8), named and written for each of the 100 factory presets.
- **Output**: input and output meters, mix, look-ahead limiter and ceiling, and the latency it reports; plus 64-step Undo/Redo (`⌘Z` / `⌘⇧Z`) and A/B across parameters, routes, curves, macro names and imprints.

`pf-render` (`tools/render.cpp`) renders a preset over deterministic test material, offline, for listening and measuring.

## Playing the new banks

Run a held bass note through **Answering Machine** in Speech and turn **Reply** to shift the vowel and pitch of the filter. Try **Acid Flashback** in Rave with a broken beat and use **Melt** to bring the accents closer together. In Foundry, play MIDI notes against **Bell Factory** to tune its ringing peaks. For a longer movement, try **Aurora Drift** in Tides on a pad, then send a snare to **Rimshot Spring** in Dub.

Programs 1–50 keep their numbers and sound at rest. Loading them again brings up the revised macro routes, so check existing automation when you reload a sound. Programs 51–100 each have a drawn Motion curve. The wheel changes its depth, pressure adds drive, and slide moves another axis of the cube. Every preset leaves at least four free routes.

## Building

```sh
cd products/pole-field
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

The editor's scripted sessions (`tests/ui/scripts`) run as tests; `build/dev/ui/pf-ui-snapshot` renders the editor without a window.

To install into `~/Library/Audio/Plug-Ins` on macOS, configure with `-DPF_INSTALL_PLUGIN=ON`; every build then copies the VST3 and Audio Unit there:

```sh
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DPF_INSTALL_PLUGIN=ON
cmake --build --preset dev
```

## Licence

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
