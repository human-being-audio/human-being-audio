# Kick Stencil

Phase-locked neurofunk kick drum synthesizer for macOS, Windows, and Linux (VST3, AU, CLAP, Standalone).

## Architecture
- **Four Pure-DSP Cores (`CORE`):** Analytical `Sine`, discrete nonlinear `Twin-T` bridged-T analog drum resonator, `Harmonic` 6-partial additive bank with Schroeder / Peak-Min crest-factor phase solver, and `Membrane` (Berger tension-modulated stiff circular Bessel modes + Helmholtz drum cavity).
- **Analytical Spline Envelopes + Zero-X:** Non-periodic piecewise pitch and amplitude splines integrated via 4-point Gauss-Legendre quadrature for sample-exact phase continuity, plus automatic terminal `Zero-X` tail snap to eliminate loop boundary clicks.
- **Pure-DSP Impact (`IMPACT`):** Six modal beaters (`Felt`, `Wood`, `Plastic`, `Leather`, `Metal`, `Dirac`), transient 2-op FM, dynamic SVF noise burst (decays are times to −60 dB), and optional drag-and-drop Click WAV with automatic phase/onset alignment.
- **Phase-Native Sculpting (`SHAPE`):** Zero-crossover 3-band balance (`Sub` / `Body` / `Click`), envelope-native Attack / Body / Tail shaping, 12 shapers (`Tube`, `Tape`, `Soft`, `Hard`, `Fold`, `Parabolic`, `Asym 7:1`, `Asym 4:1`, `Digital Wrap`, `Rectifier`, `Soft Bounce` through ADAA2 on the studio's shared models, and `Asym`, a drive-dependent bias curve with analytical DC cancellation) HIIR-oversampled at the `Quality` setting (`4×` / `8×` / `16×`) and at `16×` for WAV bounces, and zero-phase Box-Cut notch.
- **Sub-Link & Master (`MASTER`):** All-pass `PhaseRotator` (`0..360°`), 8-stage phase disperser, a memoryless `C²` sample-peak safety ceiling (it adds no latency; the shaper's oversampler adds 5 samples at `4×` and 6 at `8×`/`16×`, reported to the host), and live sidechain bass alignment (`Match Phase` + YIN `Tune Root`).
- **Modulation:** eight assignable macros (the host's first eight parameters; each of the 100 factory kicks opens with a three-route gesture such as Snarl on Neuro Core 52 or Laser on Ion Cannon, written by `tools/assign_macros.py` and audited with the studio's macro audit), a 16-slot matrix with a response curve per route, two drawn one-shot envelopes restarted by every hit, an LFO, Velocity, Note and Random per hit. Velocity sets the hit's level, and acts on anything else only through routes the matrix shows (by default on `Force`, `Beater tone` and `Noise tone`).
- **Context Composer (`COMPOSE`):** Four-slot Kit Matrix (`A · Main`, `B · Ghost`, `C · Double`, `D · Sub`), 16/32-step velocity/slot/ratchet sequencer, built-in Reference Sub-Bass, sample-0 key-tagged 16x WAV drag, and 960-PPQ MIDI drag.

## Building
```bash
cd products/kick-stencil
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

## License
PolyForm-Noncommercial-1.0.0.
