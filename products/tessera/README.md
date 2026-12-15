# Delaunay

2D Voronoi timbre-terrain granular and extrema-locked polyphonic synthesizer (`VST3`, `AU`, `Standalone`).

## Highlights
- **2D Voronoi Timbre Terrain:** Tessellates any dropped audio file (`WAV`, `AIFF`, `FLAC`, `OGG`, `MP3`, up to 16 s at 48 kHz / 768k frames) or six built-in studio soundscapes (*Glass Choir*, *Bowed Metal*, *Tape Keys*, *Reese Morph*, *Pluck Harp*, *Rain & Foley*) into 96 Lloyd-relaxed convex Voronoi facets across **Timbre**, **Pitch**, and **Time** projections.
- **Silk, Cloud & Prism Extrema-OLA Engine:** 12 polyphonic/mono/legato/MPE voices × 8 grains per voice with YIN fundamental pitch-locking (`<= 5 cents`), rate-aware mid-overlap WSOLA phase continuation, C² adaptive grain windowing, empirically measured stereo coherence loudness compensation, and per-grain upward-pitch anti-aliasing.
- **Playable Voronoi Stage & WAV Drag-Out:** Drag the terrain to move what your keyboard plays, or turn on `Touch` to play notes or chords with your mouse (Shift-click or scroll it for Note / 5th / Min9 / Maj7; `Hold` latches hands-free), right-click any cell to `Freeze`, inspect cells and active grain pips on the live waveform timeline strip, drag directly on the `Grain Prism` (Size × Smoothness, wheel for Density) and `Sculpt` pad (Cutoff × Warmth, wheel for Sub), and drag rendered stereo stems straight into your DAW via `WAV ↗`.
- **23 Studio Filters, HIIR ADAA2 Warmth, Mono Sub Lock & 8×8 Kronecker Halo:** Per-voice HIIR polyphase half-band oversampled 23-model filterbank & ADAA2 Warmth (`1×` 0-sample live, `2×`/`4×` live or `ON RENDER`), lowest-note phase-locked 24 dB/oct Linkwitz–Riley Mono Sub Anchor (`>= 0.995` correlation), and 8×8 Kronecker unitary diffusion with 2-stage allpass pre-diffusion and Catmull-Rom octave shimmer.
- **Modulation & Workflow:** 32-slot via-scaled modulation matrix with per-route response curves, 4 drawable Motion curve lanes, live `Orbit X/Y` sources, 36 cross-genre factory presets with 8 performance macros each, level-bounded `Mutate`, MIDI CC Learn, `ON RENDER` oversampling, Undo/Redo, and A/B compare.

## Building
```bash
cd products/tessera
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```
