# Peak Mantle

A four-stage dispersive peak-conditioning, phase-coherent multiband OTT, 24-band Bark perceptual masking clipper, and 4x oversampled safety limiter with a modulation matrix, by Human Being Audio.

Peak Mantle cascades four dedicated loudness and crest-control engines so buses and masters reach competitive density with dramatically less intermodulation harshness than conventional clip-and-limit chains. Every stage runs cleanly in `Precision` mode (exact 256-sample latency with 257-tap Blackman-Harris FIR crossovers, 65-tap Bark splitting, 8x HIIR ADAA2 clipping, and 4x inter-sample peak lookahead limiting) or `Direct` mode (0-sample latency for live monitoring and tracking).

## What it does

- **Stage 1 — Dispersive Chirp.** A cascade of 4, 8, 12, or 16 unity-magnitude biquad allpass sections (`|H(f)| = 0.000 dB` flat from 20 Hz to 20 kHz) with an adjustable `Sub Anchor` frequency that protects low-end phase integrity while dispersing upper-harmonic peaks to reclaim transient headroom before nonlinear processing. Supports `Down` and opposing `Split` stereo chirp polarity.
- **Stage 2 — Phase-Coherent 3-Band OTT.** Upward and downward RMS multiband compression with independent Low, Mid, and High crossovers, per-band gain, down/up thresholds, global `Depth`, `Time`, and `Tilt` controls, plus switchable 257-tap Blackman-Harris FIR (`Precision`) or LR4 (`Direct`) crossovers that null below -110 dB at 0% Depth.
- **Stage 3 — 24-Band Bark Perceptual Masking Clipper.** Real-time 24-band Zwicker critical-band spreading and Terhardt threshold-in-quiet analyzer (`hba::dsp::BarkMaskingAnalyzer`, `modules/dsp/include/hba/dsp/bark_masking.h`) allocates peak shaving proportionally to masked energy across four Bark regions before an 8x/4x/1x HIIR oversampled ADAA2 ceiling stage (`Perceptual`, `Hard`, `Soft`, `Warm` modes, plus `Post Tilt` and parallel `Mix`). Empirical sine-and-chord benchmarks confirm >= 4.5 dB lower audible intermodulation distortion above the masking floor than memoryless hard clipping at matched -6 LUFS.
- **Stage 4 — 4x Oversampled Safety Limiter & Metering.** Dual-stage program-dependent `Auto Release`, continuous stereo `Link`, sample-aligned `Delta` audition, LUFS-matched `Auto-Gain`, live ITU-R BS.1770-4 momentary/short-term/integrated LUFS and PSR metering, a Peer Field Bus publish tap for cross-track coordination, and a causal zero-delay inter-sample guard in `Direct` mode.
- **The pictures are the controls.** The Waveform Horizon, 24-Band Bark Masking headroom display, Dispersive Chirp group-delay canvas, 3-Band OTT transfer curves, Bark Clip shaper, and Limit meter are drawn straight from `core/include/cr/crest.h`, verified against the engine by sine-probe and DC-step truth tests (`tests/engine/TruthTests.cpp`).
- **Modulation & 34 factory presets.** Four Motion modulators, an input/sidechain envelope follower (`Env`), MIDI `Key` (glided), `Bend`, wheel, `Slide`, and pressure, eight named loudness-compensated macros per preset (host parameters 1 to 8), and a 32-slot matrix with per-route response curves and `via` scaling.
- **Output & workflow.** Dry/wet `Mix` with session-level `Mix Lock`, a `Latency` mode and `Oversample` that presets, Undo and A/B leave alone, sample-aligned host bypass in both `Precision` and `Direct` modes, 64-step Undo/Redo, and A/B comparison.

`cr-render` (`tools/render.cpp`) renders any preset over deterministic mastering, drum-bus, neuro-bass, and vocal signals offline for empirical listening and measurement.

## Building

```sh
cd products/peak-mantle
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

To install into `~/Library/Audio/Plug-Ins` on macOS, configure with `-DCR_INSTALL_PLUGIN=ON`:

```sh
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DCR_INSTALL_PLUGIN=ON
cmake --build --preset dev
```

## Licence

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
