# Valence

Dual-filter HyperSaw, bandlimited mipmapped wavetable, and inter-filter ADAA2 saturation polyphonic synthesizer (VST3, AU, Standalone) by Human Being Audio.

## Highlights
- **16-Voice Poly / Mono / Legato Engine** with zero-allocation `[[clang::nonblocking]]` real-time DSP and selectable 1× / 2× / 4× HIIR oversampling.
- **Oscillator 1 & 2 Modes**:
  - **HyperSaw** (1.0–9.0 continuous saws with expanding detune span, piecewise linear-to-exponential detune curve, exact $1/\sqrt{N}$ constant-power RMS normalization, and stereo spread)
  - **Classic VA** (PolyBLEP Saw, variable PWM Pulse, Triangle, Sine)
  - **Bandlimited Mipmapped Wavetables** (8 clean-room Fourier-synthesized 16-frame wavetable banks with trilinear phase × morph × mip interpolation)
  - **WavePWM** (`WT(φ) − WT(φ + pw)`) & **Formant** (2-stream staggered Hann-windowed pulsar synthesis)
  - **Hard Sync**, **Phase FM**, **Ring Modulation**, phase-coherent **Sub Oscillator**, and stereo **Noise**
- **Dual Filter 1 & Filter 2** (`Serial 4`, `Serial 6`, `Parallel`, `Split` + Cutoff Link) featuring ZDF SVF (`LP 12/24`, `HP 12`, `BP 12`, `Notch`), **Analog Ladder (6 / 12 / 18 / 24 dB/oct)** with optional Post-Pole-1 saturation and `-84 dBFS` thermal noise self-oscillation seeder, **3-Formant Vowel**, and **Comb+ / Comb−**.
- **Inter-Filter ADAA2 Saturation Bank** (`Off`, `Light Asym`, `Soft Asym`, `Tube Asym`, `Hard Asym`, exact $C^1$ `Parabolic C1`, `Sine Fold`, `Digital Wrap`, `Bit/Rate`) with reciprocal exponential drive/makeup and DC blocking.
- **Built-in Master FX Rack**: optional `Vintage Air` shelf (`+1.5 dB @ 17 kHz`), 6-stage stereo allpass phaser, stereo chorus, warm ping-pong delay, 4-line modulated Hadamard FDN reverb, and look-ahead true-peak limiter.

## Building

```bash
cd products/valence
cmake --preset dev -DVL_INSTALL_PLUGIN=ON -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev --output-on-failure
```
