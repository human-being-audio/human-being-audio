# Vernier

Twelve-voice sampler synthesizer with a vintage converter and a morphing z-plane filter (`VST3`, `AU`, `CLAP`, `Standalone`).

## Highlights
- **24 sources or your own sample:** Twelve 64-frame scan tables (Formant Choir to Synth String) and twelve samples (Minor 9 Stab, Jungle Break, Reese Sub, Vocal Chop and more), or drop a WAV, AIFF or FLAC anywhere on the editor or press `LOAD`: up to 30 s, its pitch detected, up to 16 slices placed on its transients, and the sample saved inside the session.
- **Loop windows in four play modes:** `Chromatic`, `Wavescan` (smooth or stepped through a scan table's frames), `Slice` (up to sixteen slices from C4) and `Loop Synth`, played `Forward`, `Reverse`, `Ping-Pong`, `Step` or `One Shot`, with a crossfaded seam, zero-crossing lock, Freeze, Start Random and Velocity to Start.
- **A converter you play:** every voice through its own sample-and-hold clock (4 to 48 kHz), 6- to 24-bit quantiser with optional µ-law, `Hold`, `Linear`, `Cubic` or `Sinc` interpolation, `Butterworth`, `Warm 12 dB` or `Raw` reconstruction filter, preamp and sub-octave.
- **Morphing z-plane filter:** sixteen pole-and-zero models (`Peak Morph` to `Allpass Warp`), 6- or 12-pole, morphed, swept, transformed and driven per voice, with keytrack, its own envelope and velocity.
- **The caliper:** the whole source with the loop window's jaws (drag across for Start, up and down for the converter's clock, wheel for length), the crossfade and every voice's playhead as they play, slices or the scan table's frames in depth, the z-plane map and response over the live spectrum, the converter's staircase, voices and a stereo scope; `PLAY`, `HOLD`, a chord button and `WAV` drag-out of the current sound.
- **Bus and space:** bus drive, ensemble, a tempo-synced ping-pong dub delay and a Shimmer Room, then output and limiter.
- **Modulation & workflow:** 57 factory presets in eight categories with eight level-compensated macros each, four LFOs and two function generators with drawable shapes, a 32-slot via-scaled matrix with per-route response maps, MPE, level-bounded `Mutate`, MIDI CC Learn, Undo/Redo and A/B compare.

## Building
```bash
cd products/vernier
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```
