# Subprint

Non-destructive resampling Reese & bass sculpting synthesizer, by Human Being Audio.

Subprint pairs a zero-aliasing 7-voice analog Reese, soft/hard sync, and through-zero FM oscillator core with a serial nonlinear bass-sculpting bench (Filter 1 → ADAA2 Shaper → Dual-Notch/Phaser → Elastic Dispersion → 3-Band Controlled Density) and a live, non-destructive multi-generation resampling engine (**Strata**). Print a 1–4 bar bass pass internally in milliseconds, play it chromatically so beating and filter sweeps pitch-scale organically, scrub or stack generations (`Gen 1 → Gen 2 → Gen 3`), and keep a clean phase-locked mono sub anchored to the live played note. Every generation stays open: go back to any print, change the sound it was made from, and the prints after it are made again.

## Playing the bank

Start with **Pirate Signal** and play two short low notes followed by a held one. Raise **Rewind** to open the first filter while the second sweeps down and the voices pull apart. Use the wheel to bring the syncopation forward. On **Steel Mandible**, **Grind** bends the core tone and pushes the shaper off centre. Try **Ghost Train** with a sustained note to hear **Haunt** pitch the reversed print against the live bass.

The first 40 host programs keep their numbers and starting sounds. Loading one again brings in the revised matrix, so check any automation that plays the macros. Programs 41–100 add Pirate Radio, Steel Mill, Night Bus, Sound System, Call Back and Ghost Prints. Every sound leaves at least four matrix slots for your own routes.

## Highlights

- **Gen 0 · Zero-Aliasing Reese & Formant Grain Core**: 8 oscillator engines (`Analog Reese`, `Soft Sync`, `Hard Sync`, `TZFM`, `Pulse Reese`, `Sub Fold`, `Saw Stack`, `Formant Grain`), up to 7-voice stereo unison, Mono, Legato and 4-voice poly play modes (including chromatic Poly 4 Strata chords anchored to a lowest-note mono sub), and a dedicated phase-locked mono sub with 2nd/3rd harmonic warmth and 360° Hilbert phase rotation.
- **Gen 1 · Serial bass processing**: 9-mode Filter 1 with keytracking (`LP 24`, `BP 12`, `Notch`, `Comb`, `Formant`, `Post-P1`, `Stagger 5`, `FreqShift`, `VariSlope`), 14-mode drive bank with gain compensation (ADAA2 shapers `Tube`, `Fold`, `West Fold`, `Sine`, `Clip`, `Parabolic`, `Asym Soft`, `Asym Tube`, `Wrap`, `Rectifier`, `Bounce`, pedal models `Mid Drive` and `Metal Fuzz`, plus key-tracked `Key Crush`), stereo post-drive Filter 2 (`Notch`, `Dual Notch`, `LP 12`, `BP 12`, 12-pole `Phaser`, `Peak`), 6-stage allpass Dispersion, and phase-coherent 3-band Density.
- **Gen 2 · Live Non-Destructive Resampling (Strata 2.0)**: 1-click internal resampling (`PRINT`) & multi-generation re-sculpting (`STACK +1`, up to 32 prints), each print a tile that opens onto its own settings, matrix and Motion shapes, saved with the session and in presets, with 4-level half-band FIR mipmapped playback, click-free equal-power loop wrap, `Forward` / `Reverse` / `Ping-Pong` / `Scrub` / dual-Hann granular `Freeze`, `Parallel` and live `Re-Sculpt` routing, tunable Band Split & Fine Tune, YIN pitch-detected 16-tap Lanczos WAV import, and instant 8× oversampled drag-to-DAW WAV export.
- **Studio Kit UI & Unified Motion Engine**: Permanent Hero Stage pairing 5 60 fps organic X/Y performance worlds (`Sculpt`, `Reese`, `Strata`, `Disperse`, `Abyss`) with the Strata card above 8 graph-driven station pages, 6 shared studio-kit modulators (musical lengths up to 32 bars, stepped Speed, Feel, Swing, 90+ factory shape bank, live curves), 32-slot modulation matrix with per-route `MapCurve` responses, 8 macro controls, and an audible-fingerprint preset library.

## How prints are kept

A print is a recipe: the settings, routes, Motion shapes, macro names, tempo, rate and root it was made from (`ln/print_recipe.h`), rendered from the print below it. Rendering a recipe is deterministic, so a chain made again is the same audio, and only what an edit reaches is rendered. A session keeps each recipe beside the last print's audio, which 2.2 and earlier play. A preset keeps the recipes alone, and only when the preset's own sound would not make the same prints; Subprint 2.2 and earlier refuse such a preset. Imported audio, and prints from sessions saved before 2.3, have no recipe and do not open.

## Opening an older Strata session

Subprint imports a referenced audio file when it is still available and embeds its stereo samples the next time the project is saved. For a Gen 2 print stored as a recipe, Subprint renders it using the previous reader’s root and tempo rules. The Strata label shows “Stack unavailable” for a metadata-only stack or “File unavailable” for a missing import. Saving preserves the file reference. Put the original file back at its saved path and reopen the project to recover it. Clear or replace the print to remove the reference.

## For developers

- `engine` preset: core, engine and their tests, no JUCE or Visage. `dev` preset: everything. The 100 factory presets are in `presets/`.
- `ln-render <out.wav> [--preset <file.json>] [--note <midi>] [--bpm <bpm>] [--bars <n>]` renders a preset to a 48 kHz stereo `.wav`, printing a Strata generation first when the preset asks for one. `ln-ui-snapshot` renders the editor to a PNG.

```sh
cmake --preset engine && cmake --build --preset engine && ctest --preset engine
```

## Licence

`PolyForm-Noncommercial-1.0.0`. See [LICENSE](LICENSE).
