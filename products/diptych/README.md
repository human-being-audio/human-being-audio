# Diptych

Diptych pairs any two of 45 filters in series, in parallel, left and right or mid and side. Click either model above the response to browse by instrument. The thumbnails compare filters at a common setting. The page below shows the selected model at your settings and stays playable while you browse.

## Try the bank

Start in Signature. On a bass line, turn Snarl in Razorwire Reese to move the Neuro Snarl and Edge LP 24 filters in opposite directions. Try Spring in Night Bus Dub on a short chord to change the comb tuning, then bring in Skank for a second rhythmic pulse. In The Last Payphone, turn Speak to move the Talkbox formants against the band-pass filter.

The first 33 host programs retain their numbers. The 67 additions include a featured sound for each of the six Nitride and sixteen Kymogram filters, sixteen Hybrids pairing the families, eight Signature patches, six breaks in Rhythmic, six bass treatments in Character, five Stereo presets and four sidechain setups in Follower. For Kick Lantern, Negative Space, Answering Machine and Breathing Room, send a separate track to the sidechain input. Every new fourth macro brings in Mod 2, and all programs leave at least four routes free.

## The filters

- **Studio** covers the original 23 shared models, grouped by their use in HBA-2X9, Tract Form and Diptych. Clean state-variable shapes, four ladder taps, Sallen-Key, variable slopes, Vowel, Stagger 5, tuned combs and a frequency shifter use the same `hba::dsp::Filter` as before.
- **Nitride** brings Sine LP 24, Comp LP 24, Edge LP 24, Diode 18, Morph 12 and Phase Warp with their original feedback and saturation. Try Morph 12 at 50% for a notch, then compare Diptych Morph at 50% for a band-pass.
- **Kymogram** brings all 16 Z-plane models in their 12-pole form. Frequency moves the entire map, Transform changes resonance widths, and Morph travels between two designs. Diptych plays Kymogram's coefficients through equivalent state-variable sections to keep fast sweeps stable.

The original Model parameter keeps its 23 host automation steps. Each filter's new Instrument setting selects a Nitride or Kymogram model or returns to Studio. It saves with the preset and session. Choosing a Studio model in the browser returns control to Model and its automation.

## What it does

- **Four circuits.** Serial, Parallel, Left/Right and Mid/Side, with `Balance` leaning the sound on one filter or the other and `Link` making Filter 2 follow Filter 1. `Spread` sets a filter apart left and right.
- **The response is the control.** The stage draws each filter's own curve and what the whole circuit does in to out, in each channel, from the formulas the engine runs (`core/include/dp/circuit.h`); drag a filter's handle for cutoff and resonance. Tests compare the small-signal response with measured engine output in magnitude and phase (`tests/engine/TruthTests.cpp` and `InstrumentTests.cpp`).
- **Modulation.** Four Motion modulators (tempo-synced, retriggered, one-shot or free, with drawn shapes), the envelope follower (`Env`, from the input or the sidechain), MIDI `Key` (glided; +100% moves the cutoff control one octave per octave), `Bend`, the wheel, `Slide` and pressure, and eight macros route to any continuous parameter through a 32-slot matrix. Every route has its own response curve, and any route can be scaled by a second source (`via`: the wheel sets how far Mod 1 sweeps).
- **100 factory presets with eight macros each** (host parameters 1 to 8), named and written for each factory preset.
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

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
