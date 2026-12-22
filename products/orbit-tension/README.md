# Orbit Tension

A four-node cross-feedback modulation, nonlinear resonance, and live audio-morphing space effect by Human Being Audio.

Four parallel or cascaded effect nodes wire together through four DP/4-style routing topologies (`Serial`, `Dual`, `Quad`, and `Cross`) with bipolar cross-feedback regulated by a passive energy tank, an asymmetric ESP bus saturator, an LR4 Mono Sub Shield, a 23-model post filter with 1 kHz tilt, and an interactive Orbital Morph Arena built to be played live with a mouse.

## What it does

- **Eight hardware-derived node engines, any slot (A, B, C, or D):**
  - `Phaser-DDL` — 4-, 6-, 8-, or 12-stage asymmetric ZDF allpass cascade with re-entrant 3:2 stereo feedback delay.
  - `Doppler` — 3D binaural acoustic orbit (up to 32 m max distance) with counter-rotating Horn+Rotor feedback and Sample-and-Hold 3D coordinate stepping on negative feedback.
  - `Van der Pol` — envelope-tracked bounded discrete relaxation oscillator-filter that entrains to incoming audio for liquid neuro snarl and formant growl.
  - `Cavity` — tunable three-band resonant enclosure (`264 / 736 / 6332 Hz` ratios) with 3-wall stereo reflections and transient scale bend for dub horns, club boxes, and metallic hits.
  - `Octa-Chorus` — eight staggered stereo-modulated delay voices spanning jet-flange to symphonic quadrature chorus.
  - `Vortex` — six-tap echo-to-resonator morphing constellation delay with Kronecker orthogonal scattering and Hann-windowed reverse slices on negative feedback.
  - `Micro-Pitch` — dual-window stereo pitch shifter spanning symphonic chorus detune through `+12/+7` shimmer and `-12/-5` dark sub spirals.
  - `Non-Lin Halo` — non-exponential early reflection window (steep reverse-suction swell to tight gated slam) feeding a four-line Kronecker halo diffuser.
- **Playable Orbital Morph Arena:** Drag the glowing orb across X (`Morph`) and Y (`Swirl`) in `Latch` mode or arm `Spring` for critically damped elastic return on mouse-up, toggle `Sync` to lock delays and orbits to host BPM, hold `Freeze` to lock active delay and halo loops indefinitely, Shift-click nodes to mute/unmute, right-click nodes to swap engines on stage, or click `Mutate` for a single-undo curated randomization.
- **Cross-feedback & ESP saturation:** Bipolar `B -> A`, `D -> C`, and `Spiral` loops feed through an asymmetric saturator and a passive energy tank that prevents runaway clipping even at extreme settings.
- **Sub Shield, Post Filter & Tilt:** An LR4 crossover keeps sub-bass strictly mono and untouched below `Mono Below` (`20–300 Hz`), while the wet high band passes through any of the studio's 23 filter models (`hba::dsp::Filter`) plus a 1 kHz bilinear tilt shelf.
- **Empirical truth tests:** Drawn frequency responses for `Phaser-DDL`, `Cavity`, and `Tone & Space` (Post Filter + Tilt) are generated from `core/include/co/field_law.h` and held against sine probes through the engine within 0.05 dB (`tests/engine/TruthTests.cpp`).
- **Modulation & 100 factory presets:** Four Motion modulators, input/sidechain `Env`, MIDI `Key` (glided), `Bend`, `Wheel`, `Slide`, `Pressure`, and eight bespoke loudness-compensated macros per preset route through a 32-slot via-scaled modulation matrix with per-route response curves.

## Where to start

The first 36 host programs keep their numbers, including Init. The next 64 appear under five tabs. Each row below gives you a different way to play them.

| Library tab | Try this | Play it |
| --- | --- | --- |
| Space | Kingston Relay | Raise Throw on the last chord of a phrase to leave a trail of repeats. |
| Drums | Snare Guillotine | Stretch the gated reflections with Gate, then tune the hit with Shell. |
| Bass | Rottweiler | Sweep Snarl across a held low note and shape its resonance with Jaw. |
| Vocals | Two Takes Apart | Ease up Double for a wider pair, then add the chorus with Stack. |
| Motion | Cathedral Rotor | Push Fast on a sustained organ chord to accelerate the rotor. |
| Motion | Mirror Canon | Trade the upper and lower voices with Treble and Bass. |
| Motion | Gravity Well | Push Collapse across a fill until the echoes become a metallic ring. |
| Space | After the Lights | Turn up Goodbye to darken the repeats and let the room take over. |

Each of these patches starts with its signature gesture on macro 1. Macro 4 brings a Motion lane into the stereo width via the matrix. The last macro moves the sound closer or further away.

`co-render` (`tools/render.cpp`) renders any preset over deterministic multi-genre material offline for listening, measuring, and macro audits.

## Building

```sh
cd products/orbit-tension
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

The editor's scripted sessions (`tests/ui/scripts`) run as tests; `build/dev/ui/co-ui-snapshot` renders the editor offscreen without a window.

To install into `~/Library/Audio/Plug-Ins` on macOS, configure with `-DCO_INSTALL_PLUGIN=ON`:

```sh
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DCO_INSTALL_PLUGIN=ON
cmake --build --preset dev
```

## Licence

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
