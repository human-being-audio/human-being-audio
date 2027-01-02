# Apside

**Twelve-voice polyphonic 4D driven limit-cycle synthesizer with real-time neural Jawari curved-bridge contact filter.**

Apside pairs two physical-dynamical sound primitives built from scratch:

- **4D Pitch-Locked Driven Limit-Cycle Oscillator**: Eight GPU-trained autonomous/driven dynamical species (*Neuro Fracture*, *Siren Vocal*, *Glass Torus*, *Acid Fold*, *Brass Lip*, *Hollow Reed*, *Plasma Sync*, *Sub Turbine*) integrated per sample with exact 1V/Oct tracking and four continuous dynamical controls — **Pinch** (saddle-node orbit velocity warp), **Bifurcate** (real $\mathbb{Z}_2$ Mathieu period-doubling sub-harmonics), **Torus** (quasiperiodic 2-torus evolution), and **Catch** (physical 50 ms outer-ring embouchure transient) — paired with unison detune, a phase-locked sub anchor, and a per-voice resonant tone filter.
- **Neural Jawari Curved-Bridge Contact Filter**: A 48 kHz hybrid causal GRU (distilled from an exact 16×-oversampled 768 kHz Signorini–Newton unilateral collision PDE) coupled to an analytical 3-mode bouncing resonant bridge with MIDI key-tracked **Recoil Hz**, continuous **Press**, **Curve**, **Yield**, **Recoil**, **Span**, stereo bridge tilt, and optional external sidechain feed onto the bridge.
- **Studio Platform**: 12-voice polyphony with MPE, microtuning, 4 bar-locked Motion lanes, a 48-slot Modulation Matrix with per-route response curves, 8 per-preset macros, LR4 Sub-Mono crossover, three-phase ensemble, Hadamard crystal echo, and linked output soft-clip limiting.

## Build & Test

```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev --output-on-failure
```

Offline render CLI:

```bash
./build/dev/tools/aps-render out.wav --preset presets/01-periapsis-reese.json
```
