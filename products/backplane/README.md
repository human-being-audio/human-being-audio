# Backplane

**Phase-Coherent 3-Way STN + Multiband Modular FX Workstation & Drawable Poly-ADAA2 LUT Lab for Human Being Audio.**

Backplane is a real-time stereo Audio FX plugin (VST3, AU, CLAP, Standalone — JUCE 9 + Visage 1.0 on `hba_studio_kit`) that splits any signal into three phase-coherent structural lanes (`STN`, `3-Band`, `M/S + Sub`, or `Parallel`), routes each lane through two oversampled modular FX slots, and finishes through a calibrated master bus and 4× true-peak limiter.

![Backplane Interface](press/screenshots/backplane-interface.png)

## 4 Phase-Coherent Splitters (Exact Unity Reconstruction)

All four routing modes run at the exact same constant latency (`stftSize + osLatency + slotLatency + limiterLatency`), with matched HIIR polyphase oversampling (`1x Fast`, `2x Studio`, `4x Ultra`) on every lane and on the dry path, and every module slot as late as every other (4 oversampled samples, Bypass included), so parallel `Mix = 50%` never comb-filters. The latency is as long in milliseconds at 96 and 192 kHz as at 48 kHz (about 45 ms, 24 ms in 1× Fast), and a change of Split Mode fades over 8 ms, into STN once its first window has filled:

1. **STN (3-Way Fuzzy Sines / Transients / Noise)**: 4× Hann² COLA stereo STFT (`2048`-pt at 44.1 and 48 kHz in 2×/4× quality, `1024`-pt in 1× Fast, twice as many points with each doubling of the sample rate, so a sound falls into the same lanes at every rate) with horizontal/vertical median tonality and transientness ratios feeding raised-cosine soft masks ($m_S + m_T + m_N \equiv 1.000000$, verified to `< -105 dB` broadband unity reconstruction).
2. **3-Band LR4 (Low / Mid / High)**: exact bilinear Linkwitz–Riley 4th-order crossovers with high-band allpass alignment (`< 0.05 dB` visual-to-DSP probe accuracy) and matching allpass dry path.
3. **M/S + Sub (Sub / Upper Mid / Upper Side)**: exact bilinear LR4 sub split with independent Mid and Side upper lanes summing back to unity.
4. **Parallel (Bus A / Bus B / Bus C)**: exact $1/3$-normalized 3-bus parallel rack for clean layering and cross-bus modulation.

## 11 Real-Time Modular FX & Drawable Poly-ADAA2 LUT Lab

Every lane hosts **2 serial slots** (6 active processors simultaneously, all zero-allocation and `[[clang::nonblocking]]`):

1. **LUT-ADAA**: Drawable Poly-ADAA2 waveshaper — edits in the interactive `LUT Lab` curve editor are delivered lock-free via `StateMailbox` and compiled zero-allocation into a 256-bin piecewise-linear table with exact closed-form quadratic $F_1$ and cubic $F_2$ antiderivatives ($F_2'' \equiv F_1' \equiv f$, `> 30 dB` aliasing suppression vs. naive lookup), persisted in plugin state, presets, Undo/Redo, and A/B slots.
2. **Loopback FM**: Audio-rate Catmull-Rom cubic self-phase-modulation delay loop with controllable damping and MIDI key-tracking.
3. **Schumann PLL**: Phase-locked loop chaos harmonizer with input-gated zero-silence VCO, continuous fractional harmonic divider/multiplier ratios, and leaky loop-filter instability.
4. **Rattle SAV**: Energy-stable Scalar Auxiliary Variable (SAV) 4-mode nonlinear modal plate resonator with pitch-invariant excitation and soft gap collision rattle.
5. **Z-Plane**: 14-pole (7 cascaded peaking biquads) log-polar morphing formant filterbank (`< 0.10 dB` visual-to-DSP match at active oversampled rate).
6. **Post-P1**: Post-Pole-1 asymmetric 24 dB/oct TPT ladder smoothly morphing into a 5-band staggered parallel talking bandpass bank.
7. **Pedal Drive**: 6-model ADAA2 voiced stompbox overdrive paired with a closed-form ADAA2 five-cell West Coast wavefolder with group-delay-aligned internal wet/dry mixing.
8. **Trans Chirp**: Unity-sum dual-RMS transient shaper feeding up to 16 cascaded unity-magnitude allpass dispersion stages (`|H| == 1.000` across fractional Dispersion via pole interpolation).
9. **Bode Shift**: Laurent de Soras elliptic two-path Hilbert single-sideband frequency shifter with bipolar Shift Hz, stereo spread, and feedback.
10. **Key Crush**: Sample-rate and bit-depth decimator with MIDI key-tracking and rate-invariant reconstruction smoothing.
11. **12-Pole Phaser**: Stereo 12-stage allpass phaser with right-channel `1.18×` stereo frequency offset and bipolar feedback.
12. **Bypass**: Exact transparent pass-through.

## Master Bus, Cross-Lane Feedback & Modulation

- **Guarded Cross-Lane Ring Feedback (`C → A → B → C`)**: soft-limited, DC-blocked inter-lane feedback controlled by `Bus Feedback`.
- **Master Post Chain**: TPT SVF (Lowpass / Bandpass / Highpass / Notch), exact 1 kHz-pivoted bilinear Tilt EQ, stereo width, exact bilinear LR4 Mono Sub Shield (`40–200 Hz`, with phase-matched dry allpass), and a 4× oversampled true-peak lookahead limiter (`< 0.05 dB` visual-to-DSP match).
- **32-Slot `MapCurve` Matrix & 23 Sources**: 6 unified Motion modulators (`Mod 1..6`), 3 live pre-module lane envelope followers (`Env A`, `Env B`, `Env C`), `Centroid`, `Flux`, MIDI expression (`Wheel`, `Pressure`, `Note`), and 8 per-preset macros.
- **100 factory presets** across seven categories. The first 36 retain their host program numbers. The additional 64 give each split mode 16 new sounds, with eight named macros apiece and at least four matrix slots free.

## Play the Signature bank

Open the library from the preset name and choose **Signature**. Use the AUD loop shown below or play your own audio. Start with the first macro, then bring in the fourth to hear Motion 2 join the pattern. The wheel moves Morph X and pressure moves Morph Y.

| Preset | AUD loop | Try |
| --- | --- | --- |
| Pirate Radio | Drum Break | Turn Dial to reshape the transient layer, then add Wobble against the beat. |
| Cathedral of Tin | Choir Pad | Sweep Belfry to move the metal resonance. Bring in Sway for a slow rocking tail. |
| Underpass Choir | Neuro Bass | Open Mouth for a moving vowel, then use Chant to pulse the mid channel. |
| Velvet Guillotine | Drum Break | Turn Sever to redraw the middle band. Raise Chop for an eighth-note square pulse. |
| Glass Elevator | Pluck Arp | Ride Lift through the frequency shifter, then add Flutter. |
| Concrete Lion | Neuro Bass | Push Roar into the FM layer and add Prowl for a quarter-note lurch. |
| Dead Air Hotline | Choir Pad | Sweep Wire, then turn up Stutter to interrupt the band-limited voice. |
| Last Train to Saturn | Pluck Arp | Turn Launch for a pitched middle band and Orbit for a two-bar sweep. |

## Building & Testing

```bash
cd products/backplane

# Fast engine-only loop (core, engine, CLI bn-render, DSP & PictureTruth Catch2 tests)
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset engine
ctest --preset engine --output-on-failure

# Full plugin build (VST3, AU, CLAP, Standalone, UI snapshot/scripts, plugin tests)
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev --output-on-failure

# Verify canonical preset macros
python3 tools/assign_macros.py --check
```

## License

`PolyForm-Noncommercial-1.0.0`
