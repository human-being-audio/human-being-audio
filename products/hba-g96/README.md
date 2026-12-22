# HBA-G96

2D Voronoi timbre-terrain granular and extrema-locked polyphonic synthesizer (`VST3`, `AU`, `CLAP`, `Standalone`).

## Highlights
- **2D Voronoi Timbre Terrain:** Tessellates any dropped audio file (up to 16 s at 48 kHz / 768k frames) or six built-in studio soundscapes (*Glass Choir*, *Bowed Metal*, *Tape Keys*, *Reese Morph*, *Pluck Harp*, *Rain & Foley*) into 96 Lloyd-relaxed convex Voronoi facets across **Timbre**, **Pitch**, and **Time** projections.
- **Silk, Cloud & Prism Extrema-OLA Engine:** 12 polyphonic/mono/legato/MPE voices × 8 grains per voice with YIN fundamental pitch-locking (`<= 5 cents`), rate-aware mid-overlap WSOLA phase continuation, grain windows that fade in from silence and back to it at every Smoothness, empirically measured stereo coherence loudness compensation, and per-grain upward-pitch anti-aliasing.
- **Playable Voronoi Stage & WAV Drag-Out:** Drag the terrain to move what your keyboard plays, or turn on `Touch` to play notes or chords with your mouse (Shift-click or scroll it for Note / 5th / Min9 / Maj7; `Hold` latches hands-free), right-click any cell to `Freeze`, inspect cells and active grain pips on the live waveform timeline strip, drag directly on the `Grain Prism` (Size × Smoothness, wheel for Density) and `Sculpt` pad (Cutoff × Warmth, wheel for Sub), and drag rendered stereo stems straight into your DAW via `WAV ↗`.
- **23 Studio Filters, HIIR ADAA2 Warmth, Mono Sub Lock & 8×8 Kronecker Halo:** Per-voice HIIR polyphase half-band oversampled 23-model filterbank & ADAA2 Warmth (`1×` 0-sample live, `2×`/`4×` live or `ON RENDER`), lowest-note phase-locked 24 dB/oct Linkwitz–Riley Mono Sub Anchor (`>= 0.995` correlation), and 8×8 Kronecker unitary diffusion with 2-stage allpass pre-diffusion and Catmull-Rom octave shimmer.
- **Modulation & Workflow:** 32-slot via-scaled modulation matrix with per-route response curves, 4 drawable Motion curve lanes, live `Orbit X/Y` sources, 100 factory presets with 8 performance macros each, level-bounded `Mutate`, MIDI CC Learn, `ON RENDER` oversampling, Undo/Redo, and A/B compare.

## Playing the bank

The first 60 programs keep their numbers and their sound with the macros at zero. Every patch has its own first move and at least eight free matrix slots. In the four new groups, Macro 4 brings in a second Motion lane while the wheel adds shimmer, pressure opens the filter and Slide moves the cursor vertically.

- **Sound Systems** — Hold a low note on Dockside Fog Horn. Turn Bellow for a harder edge, then raise Shake to set the cursor moving across the terrain.
- **After Hours** — Play short chords on Split Level Piano. Hammer shortens the decay and adds warmth.
- **Toy Box** — Try repeated eighth notes on Pinball Waltz. Ricochet widens the orbit and sends more grains backwards.
- **Cathedrals** — Sustain a triad on Choir of Satellites. Ascend steps the grains up a fifth, then an octave, while the Halo widens.

Run `python3 tools/generate_presets.py` here to rebuild programs 61–100. Edit matrix assignments in `tools/assign_macros.py`, then run it with `--rewrite` and `--check` to update and verify the whole bank.

## Building
```bash
cd products/hba-g96
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```
