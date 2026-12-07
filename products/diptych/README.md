# Diptych

A dual filter with a modulation matrix, by Human Being Audio: any two of the studio's filters, wired in series, in parallel, left and right or mid and side.

Both filters are the studio's shared filter primitive (`hba::dsp::Filter`, `modules/dsp/include/hba/dsp/filter.h`): the same code, coefficients and responses that Valence, Bench and the other products play. Diptych is that primitive with nothing in front of it but modulation.

## What it does

- **Twenty-three models, either filter.** Clean state-variable shapes (LP, HP and BP at 12 and 24 dB, Notch, Peak, Allpass, Morph), saturating ladders at 6, 12, 18 and 24 dB and a self-oscillating 12 dB Sallen-Key low-pass, variable-slope LP, HP and BP, a Vowel formant filter and the five-band Stagger, tuned Comb+ and Comb-, a frequency shifter, and Thru. Each model names its own three controls (a comb's are Tune and Feedback, the vowel's Vowel and Focus).
- **Four circuits.** Serial, Parallel, Left/Right and Mid/Side, with `Balance` leaning the sound on one filter or the other and `Link` making Filter 2 follow Filter 1. `Spread` sets a filter apart left and right.
- **The response is the control.** The stage draws each filter's own curve and what the whole circuit does in to out, in each channel, from the formulas the engine runs (`core/include/dp/circuit.h`); drag a filter's handle for cutoff and resonance. Tests play sines through the engine and hold every drawn curve to it within 0.05 dB (0.004 dB as measured) (`tests/engine/TruthTests.cpp`).
- **Modulation.** Four Motion modulators (tempo-synced, retriggered, one-shot or free, with drawn shapes), the envelope follower (`Env`, from the input or the sidechain), MIDI `Key` (glided; +100% on a cutoff tracks the note), `Bend`, the wheel, `Slide` and pressure, and eight macros route to any continuous parameter through a 32-slot matrix. Every route has its own response curve, and any route can be scaled by a second source (`via`: the wheel sets how far Mod 1 sweeps).
- **Eight macros per preset** (host parameters 1 to 8), named and written for each factory preset.
- **Output.** Input and output meters, mix, a look-ahead limiter and ceiling, 2x, 4x or 8x oversampling with the latency it reports, 64-step Undo/Redo and A/B.

`dp-render` (`tools/render.cpp`) renders a preset over deterministic test material, offline, for listening and measuring.

## Building

```sh
cd products/diptych
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

The editor's scripted sessions (`tests/ui/scripts`) run as tests; `build/dev/ui/dp-ui-snapshot` renders the editor without a window.

To install into `~/Library/Audio/Plug-Ins` on macOS, configure with `-DDP_INSTALL_PLUGIN=ON`; every build then copies the VST3 and Audio Unit there:

```sh
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DDP_INSTALL_PLUGIN=ON
cmake --build --preset dev
```

## Licence

AGPL-3.0-or-later. See [LICENSE](LICENSE).
