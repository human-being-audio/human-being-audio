# Torus Glide

**Playable continuous pitch-manifold synthesizer (`VST3` / `AU` / `Standalone`)** by Human Being Audio.

Torus Glide unifies bar-locked Shepard-Risset bass & chord spirals, programmable non-pop polyphonic chord bending, and hybrid Möbius endless chord glides inside a zero-allocation, real-time-safe C++20 + Visage GPU instrument featuring a tactile **2D X/Y Pitch-Manifold Performance Surface**.

## The Editor

- **Stage:** the note readout (held, it plays), **Drone**, the six XY worlds — **Spiral** (velocity, freeze and reverse × bell), **Möbius** (flow × gravity and halo), **Copedent** (chord morph × stagger), **Abyss** (sub dive × drive), **Risset** (pulse gate × filter focus) and **Void** (interference halo × detune and width) — and the Motion source strip. The world is the manifold as it plays: Spiral's partials rising across log frequency under the bell, Copedent's five voices as ribbons through the chords, Möbius' wrapped copies, with the playhead at the bar. Drag on it to move what you play; with **Touch play** on (the Play page), a press with no key held plays the drone by itself.
- **Beside the world:** the live bell (Spiral) or the four chords with `Cap A–D` live capture, `Auto-Lead` voice-leading and `Reset` (Copedent, Möbius), and the loop as `WAV` and MPE `MIDI` to drag into the DAW.
- **Stations:** Play, Spiral, Chords, Sound, Sub, Shape, Space and Output, each a page whose picture is its control — the bell over log frequency, the chords' notes you drag, the oscillator, the sub floor and its LR4 crossover, the filter's response, the drive's transfer and the Risset gate, the halo's tail and the output's transfer — drawn from the engine's formulas through the routes, with compact values beside it.
- **Motion:** four modulators in note values, a 32-slot matrix with a response curve per route, eight macros and a preset library with measured fingerprints.

## Synthesis Engine
- **Click-Free Sample-Rate Cycle Math:** Smooth $C^1$ zero-at-boundary Sub-Anchor wrap envelopes and sample-accurate continuous cycle/pitch ramping eliminate wrap thumps and control-rate stair-stepping across Spiral, Copedent, and Möbius.
- **7 Anti-Aliased Timbres:** Nyquist-aware `Reese Saw`, `Pure Sine`, warm fundamental-anchored `Formant Choir`, bandwidth-limited `Wavefold FM`, `Pulse Sub`, `Glass Bell` and `Super Organ` (Shepard-Risset drawbar tonewheel).
- **Upper-Band Hadamard FDN Manifold Halo + Dimension Space:** Dual-stage stereo ensemble + 4-tap orthogonal Hadamard diffusion reverb strictly above `Sub X-Over`, preserving >98% mono Sub-Anchor phase coherence.
- **Studio Output & Export:** LR4 mono sub crossover, HIIR oversampled ADAA2 with 11 shapers (`Tube`, `West Fold`, `Tri Fold`, `Sine Fold`, `Clip`, `Parabolic`, `Asym 7:1`, `Asym 4:1`, `Digital Wrap`, `Rectifier`, `Soft Bounce`), 8-mode filter (`LP 12`, `LP 24`, `Bandpass`, `Neuro Notch`, `Post-P1`, `Stagger 5`, `FreqShift`, `VariSlope`), 4× true-peak look-ahead limiter, live MPE Lower Zone MIDI out (±12/24/48 st), exact bar-locked 8× `Bounce .wav`, and 960-PPQ MPE `Drag .mid`. The MIDI file uses Standard MIDI File Type 1. The first track, `MPE setup`, carries the tempo and configures the lower zone. Each of the five named voice tracks carries its note, bend range and pitch bends on its own member channel. Import the tracks together to keep their timing aligned.

## Build & Test

```bash
cd products/torus-glide
# Fast engine-only loop:
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset engine
ctest --preset engine

# Full plugin (VST3, AU, Standalone):
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DTG_INSTALL_PLUGIN=ON
cmake --build --preset dev
ctest --preset dev
```

## License
PolyForm-Noncommercial-1.0.0.
