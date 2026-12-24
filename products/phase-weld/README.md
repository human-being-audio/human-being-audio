# Phase Weld

**Cross-Track Acoustic Force-Field: 24-Band Bark Stereo-Azimuth Spectral Parting, 0° Adaptive Kick–Sub Phase Lock & Sympathetic Magnet for Human Being Audio.**

Phase Weld is a real-time stereo Audio FX plugin with an active stereo/mono sidechain bus and a 4-bus lock-free in-process Peer Field Bus (VST3, AU, Standalone — JUCE 9 + Visage 1.0 on `hba_studio_kit`). Instead of ducking and pumping competing tracks, Phase Weld lets them physically part around each other in 3D acoustic space, lock Kick & Sub to 0° phase at unity magnitude, or attract harmonically in sympathetic resonance.

![Phase Weld Interface](press/screenshots/phase-weld-interface.png)

## Core DSP Architecture

All audio paths are zero-allocation, lock-free, syscall-free, and enforced with `[[clang::nonblocking]]` (`-Wfunction-effects -Werror=function-effects`). Constant latency (`stftSize + osLatency + limiterLatency`) is phase-matched across wet and dry paths (`delay(stftSize) → Lr4Allpass(subFreq) → HIIR OS`), yielding `< -95 dB` unity wet/dry null and notch-free `Mix = 50%` across 44.1 / 48 / 96 kHz and `1× / 2× / 4×` quality modes:

1. **24-Band Bark Spectral Collision Engine (`4× Hann² COLA STFT`, 1024/2048-pt at 44.1 and 48 kHz)**: a window as long in milliseconds at every sample rate (twice the points at 96 kHz, four times at 192), Parseval-calibrated critical-band Main vs. Key energy analysis (invariant to FFT size), asymmetric Attack/Release envelopes, configurable `Focus Low/High`, `Key Tilt`, `Spread`, and `Stereo Link`, sweeping continuously from **Repel (`-100%`)** carve to **Sympathetic Magnet Attract (`+100%`)** harmonic lift.
2. **Stereo-Azimuth Spectral Parting (`Center Out`, `Key Pan`, `Mid Only`, `Side Only`)**: Rotates colliding Mid energy above `Part Floor` into consistent `+90°` positive-frequency Hilbert quadrature Side ($L = e^{+j\theta}M$, $R = e^{-j\theta}M$), carving a clean vocal/snare center pocket while conserving total L/R perceived loudness and maintaining clean mono collapse—leaving non-colliding bands bit-untouched.
3. **0° Adaptive Kick–Sub Phase-Lock Servo**: Below an exact bilinear Linkwitz–Riley 4th-order (`LR4`) split (`40–200 Hz`), a 4+4 Orchard/Bedrosian elliptic bilinear Hilbert network (`< 0.11°` quadrature error across `20–400 Hz` at `44.1–192 kHz`) measures incoming Kick–Sub phase offset and self-reference phase $\psi$ with zero $2\omega t$ ripple, smoothing in complex phasor space and holding lock cleanly between kick hits via coherence gating. A Key at another pitch keeps the phase moving, so while the Key sounds the servo leads by most of its own smoothing delay times the pitch difference, up to what it can follow, then by the average it still misses, learned over about 3 s on a copy of the sub that is never heard and brought in between the first 0.5 and 1 s of Key it trusts, as the first hits are too little to learn from. On matching tones that is `+6..+8 dB` of constructive Kick+Sub summation, at exact unity magnitude (`|H| = 0.00 dB`).
4. **3-Way Fuzzy STN Structural Weighting & Glue Bus**: Raised-cosine Sines/Transients/Noise masks ($m_S + m_T + m_N \equiv 1.000000$) let Phase Weld carve tonal pad/bass body while keeping drum transients untouched, followed by unity-sum `TransientSplit` punch, silky RMS `Body Glue`, matched HIIR `1×/2×/4×` ADAA2 `TanhShaper` drive, auto-makeup gain, and **Delta Listen (`wet − dry`)**.
5. **Lock-Free 4-Bus Peer Field Bus (`Peer 1..4`)**: Atomic ring-buffer audio and 24-Bark telemetry exchange between multiple Phase Weld instances inside the same DAW process with zero mutexes or allocations—no sidechain cabling required.
6. **Master Post-Chain & 32-Slot `MapCurve` Matrix**: Exact bilinear TPT SVF, 1 kHz-pivoted bilinear Tilt EQ, stereo width, 4× true-peak lookahead limiter, 6 unified Motion modulators, live `Key Env`, `Collision`, `Phase Err`, `Centroid`, `Flux` sources, 100 factory presets with eight named macros each, built-in paired audition scenes (`Kick + Sub`, `Vocal + Pad`, `Snare + Synth`, `Break + Reese`), and 2-bar `.wav` drag-out export.

## Factory presets

The first 36 host programs keep their numbers and their sound with the macros at zero. The next 64 come in
groups of 16 named for a pair of tracks. Put Phase Weld on the second track and feed the first into the Key.
Changing presets keeps the track routing. To try a pair without setting up tracks, choose its demo scene and
switch on Hear to include the Key.

| Programs | Pair | Demo scene | Try the first macro |
| --- | --- | --- | --- |
| 37–52 | Kick & Bass | Kick + Sub | In Vacuum Bell, turn Peal to open the filter as the kick cuts deeper into the sub. |
| 53–68 | Voice & Keys | Vocal + Pad | In Midnight Switchboard, turn Dial to bring a resonant eighth-note rhythm into the centre. |
| 69–84 | Snare & Synth | Snare + Synth | In Shutter Chords, turn Strobe to pull the top down and deepen the rhythmic filter sweep. |
| 85–100 | Break & Reese | Break + Reese | In Last Train Dub, turn Dub to bring up the resonance, then lower the filter into the bass. |

Each preset leaves at least four of the 32 matrix slots free. The first macro combines several changes.
The fourth shapes movement or timing, the seventh sweeps the filter and the eighth changes the stereo field.

## Building & Testing

```bash
cd products/phase-weld

# Fast engine-only loop (core, engine, CLI cd-render, DSP & PictureTruth Catch2 tests)
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset engine
ctest --preset engine --output-on-failure

# Full plugin build (VST3, AU, Standalone, UI snapshot/scripts, plugin tests)
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev --output-on-failure

# Regenerate the factory programs and their macro assignments
python3 tools/generate_presets.py
python3 tools/assign_macros.py --check
```

## License

`PolyForm-Noncommercial-1.0.0`
