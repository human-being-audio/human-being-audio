# Tessera

2D Voronoi timbre-terrain granular and extrema-locked polyphonic synthesizer (`VST3`, `AU`, `Standalone`).

## Highlights
- **2D Voronoi Timbre Terrain:** Tessellates any dropped audio file (`WAV`, `AIFF`, `FLAC`, `OGG`, `MP3`, up to 24 s) or six built-in studio soundscapes (*Glass Choir*, *Bowed Metal*, *Tape Keys*, *Reese Morph*, *Pluck Harp*, *Rain & Foley*) into 96 Lloyd-relaxed convex Voronoi facets across **Timbre**, **Pitch**, and **Time** projections.
- **Silk, Cloud & Prism Extrema-OLA Engine:** 12 polyphonic/mono/legato/MPE voices × 8 grains per voice with YIN fundamental pitch-locking (`<= 5 cents`), rate-aware mid-overlap WSOLA phase continuation, C² adaptive grain windowing, empirically measured stereo coherence loudness compensation, and per-grain upward-pitch anti-aliasing.
- **Playable Voronoi Stage & WAV Drag-Out:** Play polyphonic clouds directly with your mouse (`Touch`), right-click any cell to `Freeze`, scroll wheel for Grain Size or `Shift + Wheel` for Spatial Radius, sweep geometric `Orbit` paths, and drag rendered stereo stems straight into your DAW via `WAV ↗`.
- **23 Studio Filters, ADAA2 Warmth, Mono Sub Lock & 8×8 Kronecker Halo:** Per-voice oversampled 23-model filterbank, lowest-note phase-locked 24 dB/oct Linkwitz–Riley Mono Sub Anchor (`>= 0.995` correlation), second-order antiderivative saturation, and passive 8×8 Kronecker unitary diffusion with octave shimmer.
- **Modulation & Workflow:** 32-slot via-scaled modulation matrix with per-route response curves, 4 drawable Motion curve lanes, live `Orbit X/Y` sources, 36 cross-genre factory presets with 8 performance macros each, level-bounded `Mutate`, MIDI CC Learn, `ON RENDER` oversampling, Undo/Redo, and A/B compare.

## Building
```bash
cd products/tessera
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```
