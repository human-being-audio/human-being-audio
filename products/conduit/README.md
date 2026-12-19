# Phase Weld

**Cross-Track Acoustic Force-Field: 24-Band Bark Stereo-Azimuth Spectral Parting, 0° Adaptive Kick–Sub Phase Lock & Sympathetic Magnet for Human Being Audio.**

Phase Weld is a real-time stereo Audio FX plugin with an active stereo/mono sidechain bus and a 4-bus lock-free in-process Peer Field Bus (VST3, AU, Standalone — JUCE 9 + Visage 1.0 on `hba_studio_kit`). Instead of ducking and pumping competing tracks, Phase Weld lets them physically part around each other in 3D acoustic space, lock Kick & Sub to 0° phase at unity magnitude, or attract harmonically in sympathetic resonance.

![Phase Weld Interface](press/screenshots/conduit-interface.png)

## Core DSP Architecture

All audio paths are zero-allocation, lock-free, syscall-free, and enforced with `[[clang::nonblocking]]` (`-Wfunction-effects -Werror=function-effects`). Constant latency (`stftSize + osLatency + limiterLatency`) is phase-matched across wet and dry paths (`delay(stftSize) → Lr4Allpass(subFreq) → HIIR OS`), yielding `< -95 dB` unity wet/dry null and notch-free `Mix = 50%` across 44.1 / 48 / 96 kHz and `1× / 2× / 4×` quality modes:

1. **24-Band Bark Spectral Collision Engine (`4× Hann² COLA STFT`, 1024/2048-pt)**: Parseval-calibrated critical-band Main vs. Key energy analysis (invariant to FFT size), asymmetric Attack/Release envelopes, configurable `Focus Low/High`, `Key Tilt`, `Spread`, and `Stereo Link`, sweeping continuously from **Repel (`-100%`)** carve to **Sympathetic Magnet Attract (`+100%`)** harmonic lift.
2. **Stereo-Azimuth Spectral Parting (`Center Out`, `Key Pan`, `Mid Only`, `Side Only`)**: Rotates colliding Mid energy above `Part Floor` into consistent `+90°` positive-frequency Hilbert quadrature Side ($L = e^{+j\theta}M$, $R = e^{-j\theta}M$), carving a clean vocal/snare center pocket while conserving total L/R perceived loudness and maintaining clean mono collapse—leaving non-colliding bands bit-untouched.
3. **0° Adaptive Kick–Sub Phase-Lock Servo**: Below an exact bilinear Linkwitz–Riley 4th-order (`LR4`) split (`40–200 Hz`), a 4+4 Orchard/Bedrosian elliptic bilinear Hilbert network (`< 0.11°` quadrature error across `20–400 Hz` at `44.1–192 kHz`) measures incoming Kick–Sub phase offset and self-reference phase $\psi$ with zero $2\omega t$ ripple, smoothing in complex phasor space and holding lock cleanly between kick hits via coherence gating—delivering constructive `+6..+8 dB` Kick+Sub summation at exact unity magnitude (`|H| = 0.00 dB`).
4. **3-Way Fuzzy STN Structural Weighting & Glue Bus**: Raised-cosine Sines/Transients/Noise masks ($m_S + m_T + m_N \equiv 1.000000$) let Phase Weld carve tonal pad/bass body while keeping drum transients untouched, followed by unity-sum `TransientSplit` punch, silky RMS `Body Glue`, matched HIIR `1×/2×/4×` ADAA2 `TanhShaper` drive, auto-makeup gain, and **Delta Listen (`wet − dry`)**.
5. **Lock-Free 4-Bus Peer Field Bus (`Peer 1..4`)**: Atomic ring-buffer audio and 24-Bark telemetry exchange between multiple Phase Weld instances inside the same DAW process with zero mutexes or allocations—no sidechain cabling required.
6. **Master Post-Chain & 32-Slot `MapCurve` Matrix**: Exact bilinear TPT SVF, 1 kHz-pivoted bilinear Tilt EQ, stereo width, 4× true-peak lookahead limiter, 6 unified Motion modulators, live `Key Env`, `Collision`, `Phase Err`, `Centroid`, `Flux` sources, 36 factory presets with 8 audited bespoke macros each, built-in paired audition scenes (`Kick + Sub`, `Vocal + Pad`, `Snare + Synth`, `Break + Reese`), and 2-bar `.wav` drag-out export.

## Building & Testing

```bash
cd products/conduit

# Fast engine-only loop (core, engine, CLI cd-render, DSP & PictureTruth Catch2 tests)
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset engine
ctest --preset engine --output-on-failure

# Full plugin build (VST3, AU, Standalone, UI snapshot/scripts, plugin tests)
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev --output-on-failure

# Verify canonical preset macros
python3 tools/assign_macros.py --check
```

## License

`PolyForm-Noncommercial-1.0.0`
