# Varactor

West Coast Complex-Oscillator, Nonlinear CdS Vactrol Low-Pass Gate, Diode-Acid Filter & 32-Step Polymetric Parameter-Lock Synthesizer.

- **Complex Oscillator & ADAA2 Wavefolder**: Thru-zero linear FM, hard sync, ring modulation, resonant feedback oscillator, and five exact second-order antiderivative wavefolders (Five-Cell Cascade, Sine Fold, WaveWrap, Asymmetric Pinch, Chebyshev).
- **Nonlinear CdS Vactrol Low-Pass Gate**: Coupled dual-exponential cadmium-sulfide photoresistor persistence (`v_fast` + slow trap `v_slow`) driving a 2-pole resonant Sallen-Key low-pass gate (`Both`, `LP`, `VCA`, `Ping`).
- **Diode-Acid & Bass-Compensated Filter**: Zero-delay-feedback 18 dB/oct diode acid ladder, 24 dB/oct bass-compensated ladder, liquid 12 dB/oct SVF, acid bandpass, and notch morph with wow-capacitor accent surge.
- **32-Step Polymetric Sequencer & Arpeggiator**: Independent pitch and parameter-lock loop lengths (`1..32`), per-step semitone, accent, slide, ratchet (`1×..4×`), probability, and Fold/Cutoff/Ping locks with SMF `.mid` drag-out.
- **32-Slot Via-Scaled Modulation Matrix & 4 Motion Curves**: Every control reachable with live vactrol conductance, step locks, envelopes, MPE expression, and 8 loudness-compensated performance macros.

## Build & Test

```sh
cmake --preset engine
cmake --build --preset engine
ctest --preset engine --output-on-failure
```

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev --output-on-failure
```

## License

GNU Affero General Public License v3.0 or later (`AGPL-3.0-or-later`). See [LICENSE](LICENSE).
