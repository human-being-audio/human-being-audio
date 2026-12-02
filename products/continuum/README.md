# Continuum

**Optimal-Transport Spectral Geodesics, Concatenative Minimum-Phase Corpus Convolution, and Giant-FFT Time Sculpture for Human Being Audio.**

Continuum is a real-time stereo/mono Audio FX plugin (VST3, AU, Standalone — JUCE 9 + Visage 1.0 on `hba_studio_kit`) uniting three frontier DSP engines behind one constant-latency routing architecture, protected by club-ready producer guardrails.

![Continuum Interface](press/screenshots/continuum-interface.png)

## Three Frontier Engines + Cascade Fusion

1. **Engine A — Reassigned 1D Wasserstein Optimal Transport (`Transport`)**
   - Exact $O(N)$ two-pointer 1D optimal transport in log-frequency (pitch-linear) space inside a 4× COLA `StereoStft<2048>` (or `1024` low-latency mode).
   - Frequency reassignment, two-sided Laroche–Dolson spectral peak phase locking, stereo inter-channel phase difference (IPD) preservation, formant envelope preservation (`otFormant`), amplitude locking (`ampLock`), and spectral bloom feedback (`feedback`).
   - Morph toward 10 dynamic MIDI-pitchable internal target banks (`Glass Choir`, `Bowed Brass`, `Metal Gong`, `Vocal Formant`, `Neuro Growl`, `Crystal Bell`, `Foley Wood`, `Tape Swarm`, `Harmonic Organ`, `Sub Resonator`), a live stereo **Sidechain**, a frozen **Capture B** spectrum, or Continuum's own **Sculpt** buffer.

2. **Engine B — Concatenation-Driven Live Convolution (`Corpus`)**
   - Zero-allocation real-time 12-partition Uniform Partitioned Overlap-Save (UPOLS) stereo convolver across a $6 \times 6 = 36$ cepstrum-converted minimum-phase perceptual grid (**Brightness × Roughness**).
   - 8 built-in acoustic worlds (`Metals`, `Woods`, `Vocals`, `Glass`, `Foley`, `Springs`, `Caverns`, `Grains`) plus drag-and-drop **User WAV/AIFF/FLAC** auto-segmentation into a live 36-cell minimum-phase corpus.
   - Real-time input spectral centroid and roughness feature tracker (`Auto-Track`) with smooth bilinear kernel interpolation, decay length (`8–240 ms`), HF damping, and stereo decorrelation.

3. **Engine C — Giant-FFT Time Sculpture & Group-Delay Reordering (`Sculpt`)**
   - Always-on lock-free 4-bar rolling capture ring feeding a background worker (`SculptStore`) that runs a single full-phrase radix-2 Giant FFT (up to 524,288 points) with cached forward analysis for fast parameter re-sculpting:
     - **Group Delay**: continuous phase integration $\frac{d(\Delta\phi)}{dk} = -\frac{2\pi\,\Delta t(k)}{N}$ blending frequency dispersion and amplitude-prominence peak reordering.
     - **Palindrome**: zero-phase center-aligned autocorrelation time-mirror with $C^2$ crest protection.
     - **Spectral Echo**: sinusoidal group-delay modulation spawning rhythmic bar-locked pre- and post-echoes.
     - **Phase Cloud**: seamless endless harmonic freeze.
   - Bar-locked transport playback, scrub offset, and one-drag **`.wav` export** straight into your DAW.

4. **Fusion Mode — `Cascade`**
   - Runs **Optimal Transport → UPOLS Corpus** serially at the exact same constant latency (`3/2 * fftSize + limiter.latency()`) across all four modes—and pairs with `Target = Sculpt` so live audio continuously transports into its own Giant-FFT sculpted twin before entering a resonant corpus.

## Producer Guardrails & Modulation

- **Exact Bilinear LR4 Mono Sub Shield (`40–200 Hz`)**: locks the low end cleanly to mono without crossover phase smear, with the deck crossover display verified against the real DSP filter (`< 0.02 dB` across 48/96 kHz).
- **Unity-Sum Transient Bypass**: dual-RMS transient splitter lets kicks, snares, and plucks punch straight past spectral smearing.
- **Post TPT SVF + 1 kHz-Pivoted Bilinear Tilt EQ + 4× True-Peak Limiter**: zero-delay-feedback post filter (Lowpass/Bandpass/Highpass/Notch) and exact 1 kHz-pivoted Tilt (`< 0.05 dB` visual-to-DSP match) finished by a 4× look-ahead true-peak safety limiter.
- **6 Unified Motion Modulators + 3 Audio Followers + 32-Slot Matrix**: six tempo-locked or free curve modulators (`Mod 1..6`), live input **Env / Centroid / Flux** followers, MIDI expression (`Wheel`, `Pressure`, `Note`), and 8 per-preset macros routed through per-slot `MapCurve` response editors.
- **36 Factory Presets**: 10 Transport, 9 Corpus, 9 Sculpt, 8 Cascade — every preset ships with 8 sound-specific macros audited across half and full travel, 64-step Undo/Redo, and A/B compare.

## Building & Testing

```bash
cd products/continuum

# Fast engine-only loop (core, engine, CLI cn-render, DSP & PictureTruth Catch2 tests)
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

`AGPL-3.0-or-later`
