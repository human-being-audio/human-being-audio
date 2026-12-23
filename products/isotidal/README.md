# Isotidal

A twelve-voice additive instrument. Each note has a centred fundamental and up to 511 upper partials. The fundamental starts at zero phase and bypasses spectral processing, stereo movement, ensemble and echo. The output gain and ceiling act on the combined sound.

## First minute

1. Open **Tidal Glass**, select **Minor 7** and press **Hold**. Drag right across the field to spread the frequencies with Prism. Drag up to push energy towards higher harmonics with Advection. Shift slows a drag. Double-click resets the two axes.
2. Turn **Tide** and watch **Flow**. The short white marks show the input and violet columns show the result for harmonics 2–49. The field follows the most recent active note. When idle, it previews the audition root and octave. Hover over the field to read a partial.
3. Choose **Pressure Hull** for bass, **Tripwire** for rhythmic motion or **Choral Reef** for vowels. Try the wheel and pressure. Enable MPE under **Voice** for per-note pressure, bend and slide.
4. Set the root, chord and bar count next to **Hold**. Drag **WAV** to export a stereo take at the host tempo with up to 30 seconds of release. The held part can last up to 120 seconds.

## Record a performance

All musical controls are available for host automation. A patch changes the labels and routing of its eight macros in the editor. The host keeps Macro 1 through Macro 8 in fixed slots so recorded lanes survive a program change. The [parameter table](docs/parameters.json) lists IDs, ranges, units and defaults.

| Slots | Controls |
| --- | --- |
| 1–8 | Eight patch-specific macros |
| 9–16 | Shape, tilt, odd balance, scatter, anchor, width, position, import mix |
| 17–24 | Advection, viscosity, prism, stretch, breath, bandwidth, ripple, ripple phase |
| 25–32 | Cutoff, resonance, high-pass, filter envelope, phaser, rate, phase, spacing |
| 33–40 | Amp and filter ADSRs |
| 41–48 | Modulation ADSR, scan rate, scan depth, motion, velocity sensitivity |
| 49–56 | Echo, time, feedback, diffusion, ensemble, depth, rate, output |
| 57–64 | Four Motion speeds, vowel, focus, vowel mix, orbit |

Right-click a control for MIDI learn and modulation. On the field, right-click targets Prism and Shift-right-click targets Advection. The 32-slot matrix has per-route response curves and an optional second source to scale each route. Every factory sound leaves at least four free slots.

CLAP dispatches host changes at their event offsets. AU and VST3 use the parameter values JUCE delivers to each callback. The oscillator bank recalculates every 32 samples and interpolates partial gains. At 48 kHz this interval is 0.67 ms. A shorter pulse can fall between updates. For dense low chords, keep live quality at 1× and choose a higher setting under **On Render** if desired.

## Play a file

Drop one audio file or PNG on the editor, or choose **Import audio or PNG** on **Source**. A new import sets Import mix to 100%. Factory sounds scan automatically. Each new attack starts at Position. The scanner reflects at both edges, so positive and negative rates start the same way at the very edge. Set Scan depth to zero to freeze a frame, then draw a Position automation lane to set the timing yourself. Anchor controls the independent fundamental.

- An audio file accepts 64 samples through eight seconds at 8–192 kHz. A mono fold and frequency-reassigned short-time spectra yield 128 frames using one estimated fundamental for the clip. A sustained pitched sound is a useful starting point. Changing pitches and chords become timbral movement. Original phase and independent pitch tracks are discarded.
- PNG accepts up to 16 megapixels and 160 MiB. Time runs left to right and harmonic order increases logarithmically from the bottom. Bright, opaque pixels sound strongest. The first harmonic stays under Anchor control.

Analysis runs on a background worker. The most recent valid result can be undone, compared in A/B, saved to a preset and recalled in a session. The preset carries the quantised amplitude map and checksum. The original file can move.

## How the sound is made

[Bandwidth-enhanced additive synthesis](https://www.cerlsoundgroup.org/Loris/papers/icmc2002.pre.pdf) informs the combination of a coherent sinusoid and filtered noise on each upper partial. Isotidal sets the noise width from the partial's Bark band. [Coupled sinusoidal oscillators](https://www.dsprelated.com/freebooks/pasp/Digital_Sinusoid_Generators.html) run four at a time and are reseeded from accumulated phase at control boundaries.

Every spectral frame starts with the oscillator shape or imported amplitudes. Eight [viscous Burgers steps](https://hpc-math-samurai.readthedocs.io/en/latest/tutorial/1d_burgers_amr.html) use a slope-limited upwind flux on adjacent harmonic indices. Higher amplitudes travel faster. Viscosity spreads the crest. The display uses a logarithmic frequency axis. Prism and Stretch set frequencies, then the filter, vowel and phaser masks scale each line before summation. The same mask draws the response curve.

## Verification

From this directory, after configuring the studio presets, run `ctest --preset engine` for DSP and `ctest --preset dev` for the plug-in, engine and scripted editor. The pitch and gain probes in [TruthTests.cpp](tests/engine/TruthTests.cpp) inspect rendered samples. [PluginTests.cpp](tests/plugin/PluginTests.cpp) drives the host macro slots through all 100 programs. The [renderer](tools/render.cpp) accepts `--phrase keys`, `bass`, `lead`, `chord`, `pluck` or `solo`.

From the repository root, check the assignments and measure every macro at half and full travel.

```sh
python3 products/isotidal/tools/assign_macros.py --check
uv run .claude/skills/hba-preset-macros/scripts/macro_audit.py \
  --render 'products/isotidal/build/engine/tools/so-render --preset {preset} --out {wav} --phrase {phrase} --seconds 2.15' \
  --phrase 'Keys=keys;Bass=bass;Pads,Textures,Voices=chord;Plucks,Bells=pluck;Leads,Winds=lead;Pulses=solo' \
  --slots 32 --free 4 --params-key params --jobs 4 products/isotidal/presets/*.json
```
