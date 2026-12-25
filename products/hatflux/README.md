# Hatflux

Physical and metallic-circuit hi-hat, cymbal, granular shaker, and 4-lane polymetric micro-groove top-loop synthesizer for macOS, Windows, and Linux (VST3, AU, CLAP, and Standalone).

![Hatflux interface](press/screenshots/hatflux-interface.png)

## Architecture

Hatflux completes the Human Being Audio drum synthesis trinity alongside **Kick Stencil** (kicks) and **Strike Body** (snares and modal percussion), focusing entirely on expressive top-end metallic percussion and swung club top-loops:

- **6-Oscillator PolyBLEP Metallic Matrix**: Asymmetric Schmitt-trigger square cluster across five inharmonic tuning banks (classic 6-oscillator, `Tight-6`, `CR-Metal`, `Bell-6`, `Steel Grid`), five logic combiners (`Sum`, `XOR-6`, `Ring Pairs`, `CMOS-Mux`, `Cross-FM`), rail-voltage drift, and an exact Cytomic TPT SVF bandpass resonator.
- **Bronze Cymbal Plate & Physical Foot-Clutch**: Six FM pairs ring sixteen resonant bands, tuned apart for five cymbals (`B20 Bronze`, `B8 Sheet`, `Titanium`, `Trash Plate`, `Bell Dome`), and three narrower bands answer the stick. Stochastic brass sizzle rivets, continuous foot-clutch impedance and open-hat choke physics (including MIDI CC4 foot-controller support). The plate page draws every band, FM carrier and rivet from the law the engine plays.
- **Stochastic PhISEM Granular Shaker Engine**: Six physical particle bodies (`Egg Shaker`, `Cabasa`, `Tambourine`, `Maraca`, `Rainstick`, `Glass Grit`) with raised-sine wrist-throw acceleration, rebound back-flick, three resonant housing formants, stereo bead scatter, and live 24-particle telemetry.
- **4-Lane Polymetric Micro-Groove Top-Loop Sequencer**: Independent `HAT`, `SHK`, `CYM`, and `MET` lanes up to 32 steps each with per-step velocity, foot-clutch openness, micro-timing up to `35 ms` early or late, ratchets (`1×..4×`), probability, swing, deterministic humanize, automatic open-hat choke, instant club groove generators, and drag-out stereo WAV / GM MIDI export.
- **Console Tone & Space Bus**: Five physical stick-tip exciters, high-frequency air sizzle, exact TPT high-pass and 2.2 kHz studio tilt, first-order antiderivative (`ADAA1`) console saturation, vintage 12-bit variable-clock crunch, and a modulated four-line unitary Hadamard studio overhead room that sleeps cleanly to zero CPU when idle.

## Play the metal by hand

Turn on **MPE** beside PLAY on the bronze plate and enable MPE in the host. The switch starts off and follows the session across preset changes. The lower zone uses channels 2–16 for individual hits. Channel 1 keeps the shared controls and starts Top-Loop. With MPE off, normal GM kit playing and the single-key loop trigger work across channels.

Try the two sounds in **MPE Kits** with LOCK off on the micro-groove strip.

- **MPE Palm Catch** plays the kit alone. Hold MIDI note 51 for a ride. Bend up two semitones, press firmly halfway through its decay and relax. The lost energy stays gone. Strike 51 again with slide already low, then high, to hear contact move from the bell toward the rim. Next hold 46 on a different finger while you catch the ride.
- **MPE Skipping Wire** puts a sparse swung hat and a shorter shaker cycle under the hands. Start the transport at bar one. Alternate metal hits 56 and 61 on the backbeat. Sweep slide down on the second hit. Play 70 between them and slide up to pack more grains into the shaker throw. Member hits also play over Latch and leave its timing alone.

| Gesture | What changes |
| --- | --- |
| Pitch wheel | Tunes the member's metal cluster, plate or shaker shell. The default range is ±48 semitones with RPN 0 support. The physical models retain their pitch limits. |
| Slide (CC74) | Sets strike radius at impact and changes brightness as the hit rings. Also shifts the metal bandpass and shaker density. |
| Pressure | Damps the hit progressively. Channel pressure follows its member and poly pressure follows the key. |
| Lift | A gentle release lets the sound ring at its last pitch. A high release velocity catches the tail quickly. Reusing the channel leaves the released sound alone. |
| Sustain (CC64) | Defers a lift catch until the pedal rises. Channel 1 covers the kit and member pedals overlap it. CC64 is reserved for sustain. |
| Foot (CC4) | Closes or opens the hat pair. A member pedal changes only that finger's hat. |

The modulation matrix still reads shared pressure, slide and bend from channel 1. Per-hit gestures work directly in the models across the bank without using matrix slots. Groove and editor auditions stay separate from member chokes. The kit still shares the tone, room and limiter bus.

### Render a matching audio and MIDI exercise

After building the engine, run this from the Hatflux product folder. Each take plays 43 hits across four bars at 128 BPM with a 0.9-second audio tail. The flat take keeps the same notes and strike velocities. The second adds gestures. For the backing loop, switch the preset file to `101-mpe-skipping-wire.json`.

```bash
for take in hands-flat hands; do
  build/engine/tools/ss-render --preset presets/100-mpe-palm-catch.json \
    --phrase "$take" --bpm 128 --sr 48000 --out "$take.wav" --midi-out "$take.mid"
done
```

Play the MIDI through Hatflux with MPE enabled. Preserve channels 2–5 and note-off velocities on import. The MIDI carries the live hands only. Hatflux generates the backing pattern in sync with the transport.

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
