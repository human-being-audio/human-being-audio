# Timeslip

Multiband elastic and tape time-shaper, coupled fader gate, stereo time-slip and 12-slot live performance effect (`VST3`, `AU`, `CLAP`, `Standalone`) in development at Human Being Audio.

Draw time-offset and volume-gate trajectories directly on a beat-locked stage while playing twelve live slots from the stage pads, host automation or MIDI (`C3`–`B3` when MIDI Notes is enabled).

## Core capabilities

- **Causal time-offset engine.** Every point on the time curve sets a beat-locked delay offset into a continuous stereo ring buffer, turning slopes into exact varispeed playback (`+1×` horizontal, `+0.5×` half-time, `0×` freeze, `-1×` reverse, `+2×` double-time) and downward jumps into beat repeats with automatic dual-head equal-power de-click crossfading (`0.5–40 ms`).
- **Four read physics modes.** Switch between `Tape` (windowed-sinc varispeed with physical platter inertia and optional capstan flutter), `Sync Pitch` (dual-grain pitch-independent time-warp with `-24` to `+24 st` independent pitch shift), `Formant` (spectral-tilt-compensated grain playback for chords and vocals), and `Freeze Grain` (automatic micro-grain sustain whenever platter velocity approaches a stop).
- **Phase-coherent 3-band split and stereo slip.** Split audio through a 4th-order Linkwitz-Riley 3-band crossover (`Low`, `Mid`, `High`) with independent per-band Time depth, band speed scaling (`Bypass`, `1/2×`, `1×`, `2×`, `Reverse`), independent per-band Gate depth, `Sub Mono` protection, `Transient Keep` onset punch-through, and bipolar `Stereo Slip` L/R time divergence.
- **Playable 12-slot performance matrix.** Trigger twelve editable Time + Gate slots with `Always`, `Hold`, `Latch`, or `One-Shot` behaviour and independent `Launch` and `Release` quantization (`Instant`, `1/16`, `1/8`, `1/4`, `1/2`, `1 Bar`).
- **Velocity-coupled studio filter, ADAA2 drive and modulation.** Post-warp 23-model studio filter with instantaneous platter-velocity cutoff tracking, ADAA2 saturation, 1 kHz spectral tilt, four Motion modulators, envelope follower, 32-slot matrix with response curves and `via` scaling, and eight patch-specific macros per factory preset.

## Building and testing

```sh
cd products/timeslip
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

## Offline render and UI snapshot

```sh
build/dev/tools/tl-render --preset presets/01-midnight-halftime.json --out /tmp/timeslip.wav
build/dev/ui/tl-ui-snapshot --script tests/ui/scripts/stage.txt presets/01-midnight-halftime.json
```

## License

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
