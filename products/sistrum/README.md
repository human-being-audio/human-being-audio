# Hatflux

Physical and metallic-circuit hi-hat, cymbal, granular shaker, and 4-lane polymetric micro-groove top-loop synthesizer for macOS, Windows, and Linux (VST3, AU, CLAP, and Standalone).

![Hatflux interface](press/screenshots/sistrum-interface.png)

## Architecture

Hatflux completes the Human Being Audio drum synthesis trinity alongside **Kick Stencil** (kicks) and **Strike Body** (snares and modal percussion), focusing entirely on expressive top-end metallic percussion and swung club top-loops:

- **6-Oscillator PolyBLEP Metallic Matrix**: Asymmetric Schmitt-trigger square cluster across five inharmonic tuning banks (classic 6-oscillator, `Tight-6`, `CR-Metal`, `Bell-6`, `Steel Grid`), five logic combiners (`Sum`, `XOR-6`, `Ring Pairs`, `CMOS-Mux`, `Cross-FM`), rail-voltage drift, and an exact Cytomic TPT SVF bandpass resonator.
- **24-Mode Hammered Bronze Cymbal Plate & Physical Foot-Clutch**: Coupled-form modal resonator across five alloy geometries (`B20 Bronze`, `B8 Sheet`, `Titanium`, `Trash Plate`, `Bell Dome`) with audio-rate bending-mode cross-FM, von Karman high-frequency Schroeder overlap shimmer wash, stochastic brass sizzle rivets, and continuous foot-clutch impedance and open-hat choke physics (including MIDI CC4 foot-controller support).
- **Stochastic PhISEM Granular Shaker Engine**: Six physical particle bodies (`Egg Shaker`, `Cabasa`, `Tambourine`, `Maraca`, `Rainstick`, `Glass Grit`) with raised-sine wrist-throw acceleration, rebound back-flick, three resonant housing formants, stereo bead scatter, and live 24-particle telemetry.
- **4-Lane Polymetric Micro-Groove Top-Loop Sequencer**: Independent `HAT`, `SHK`, `CYM`, and `MET` lanes up to 32 steps each with per-step velocity, foot-clutch openness, micro-timing pocket (`±35 ms`), ratchets (`1×..4×`), probability, swing, deterministic humanize, automatic open-hat choke, instant club groove generators, and drag-out stereo WAV / GM MIDI export.
- **Console Tone & Space Bus**: Five physical stick-tip exciters, high-frequency air sizzle, exact TPT high-pass and 2.2 kHz studio tilt, first-order antiderivative (`ADAA1`) console saturation, vintage 12-bit variable-clock crunch, and a modulated four-line unitary Hadamard studio overhead room that sleeps cleanly to zero CPU when idle.

## Building and Testing

```bash
# Fast headless core + DSP engine build and mathematical truth tests
cmake --preset engine
cmake --build --preset engine --parallel
ctest --preset engine --output-on-failure

# Full plugin build (VST3, AU, CLAP, Standalone) + UI harness + plugin tests
cmake --preset dev
cmake --build --preset dev --parallel
ctest --preset dev --output-on-failure
```

## License

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
