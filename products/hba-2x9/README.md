# HBA-2X9

Dual-filter saw-stack, bandlimited mipmapped wavetable, and inter-filter ADAA2 saturation polyphonic synthesizer (VST3, AU, CLAP, Standalone) by Human Being Audio.

## Highlights
- **Seven Voice Modes** (`Poly 16`, `Mono`, `Legato`, `Mono Punch`, `Unison 2x`, `Unison 4x`, `Uni 4x LFO`) with zero-allocation `[[clang::nonblocking]]` real-time DSP and selectable 1× / 2× / 4× HIIR oversampling.
- **Oscillator 1 & 2 Modes** (8 each):
  - **Saw Stack** (1.0–9.0 continuous saws with expanding detune span, piecewise linear-to-exponential detune curve, exact $1/\sqrt{N}$ constant-power RMS normalization, and stereo spread)
  - **Classic VA** (PolyBLEP Saw, variable PWM Pulse, Triangle, Sine)
  - **Bandlimited Mipmapped Wavetables** (16 clean-room Fourier-synthesized banks of 32 morph frames × 8 mip levels, cubic Hermite phase interpolation blended across morph frame and mip, plus a `User WAV` bank made from an imported wavetable or recording and stored in the session)
  - **WavePWM** (`WT(φ) − WT(φ + pw)`) & **Formant** (2-stream staggered Hann-windowed pulsar synthesis)
  - **Pulse Stack** (9-voice detuned pulse), **Grain** (dual staggered pulsar grains), and **TZFM** (linear through-zero FM)
  - **Hard Sync**, **Phase FM**, **Ring Modulation**, phase-coherent **Sub Oscillator**, and stereo **Noise**
- **Dual Filter 1 & Filter 2** (`Serial 4`, `Serial 6`, `Parallel`, `Split` + Cutoff Link) featuring ZDF SVF (`LP 12/24`, `HP 12`, `BP 12`, `Notch`), **Analog Ladder** (6 / 12 / 18 / 24 dB/oct on Filter 1, 24 dB/oct on Filter 2) with optional Post-Pole-1 saturation and `-84 dBFS` thermal noise self-oscillation seeder, **3-Formant Vowel**, **Comb+ / Comb−**, 5-stage **Stagger 5**, Hilbert **FreqShift** (`±1600 Hz`), and continuous-slope **VariSlope**.
- **Inter-Filter Saturation Bank** (17 choices: `Off`, `Light Asym`, `Soft Asym`, `Tube Asym`, `Hard Asym`, exact $C^1$ `Parabolic C1`, `Sine Fold`, `Digital Wrap`, `Bit/Rate`, `Rectifier`, `Soft Bounce`, key-tracked `Key Crush`, and the `Bright Drive`, `Mid Drive`, `Scoop Fuzz`, `Octave Fuzz`, `Metal Fuzz` pedal drives: nine ADAA2 shapers, five pedal drives with ADAA2 cores, and two rate reducers) with reciprocal exponential drive/makeup and DC blocking, switchable pre- or post-Filter 2.
- **Modulation**: amp and filter ADSR envelopes, two LFOs on the studio's shared motion system (nine shapes including drawable `Custom` curves; Sync, Retrig, Envelope, Free and Free R; lengths from 32 bars to 1/32, straight, dotted or triplet, with a Speed that steps and stays in sync, swing and phase; about ninety factory shapes in banks and your own), and a 32-slot modulation matrix (18 sources, eight macros among them, to 51 destinations, each route with its own response curve).
- **Character & Master FX**: 8-mode Character stage (`Clean`, `Vintage Air`, `Sub Boost`, `Disperser`, `Fixed-Pt 24`, `Bass Enhancer`, `Stereo Wide`, `Speaker Cab`), 6-stage (12-pole) stereo allpass phaser, stereo chorus, warm ping-pong delay, 4-line modulated Hadamard FDN reverb, LR4 mono sub crossover, and look-ahead limiter.
- **72 Factory Presets.**

## Building

```bash
cd products/hba-2x9
cmake --preset dev -DVL_INSTALL_PLUGIN=ON -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev --output-on-failure
```

## License
PolyForm-Noncommercial-1.0.0.
