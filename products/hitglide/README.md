# Hitglide

A closed-loop ballistic rhythm-to-pitch continuum instrument and live break-to-tone audio effect (`VST3`, `AU`, `CLAP`, and `Standalone`) by Human Being Audio.

Hitglide solves the acoustic bridge between discrete rhythmic hits and pitched harmonic tone across the ~30 Hz human temporal-fusion threshold. A closed-loop boundary-value integrator locks every accelerating, rebounding, arcing, or bouncing-ball trajectory so the final hit lands on Beat 1 (exact integer cycle count $\int_0^T f(t)\,dt = N \in \mathbb{Z}$) while its fused apex locks to any chosen MIDI note with sub-sample precision and 0-sample latency.

## What it does

- **Boundary-Locked Ballistic Engine (`hba::dsp::BallisticSolver`).** Five continuous kinematic trajectories (`Accel`, `Rebound`, `Arc`, `Gravity`, `Stutter`) solved via piecewise 8-point Gauss-Legendre integration, with continuous `Dynamics` contouring (`-100%` gravity decay to `+100%` crescendo) and `ReleaseMode` (`Cut`, `Snap`, `Ring`). Mid-flight live mouse bends (`Curve`, `Apex`, `Dynamics`, `Target Pitch`) re-solve smoothly at audio rate while maintaining Beat-1 alignment and pitch lock.
- **User Sample Drop, 4-Slot Band-Selective Capture & 6-Hit Kit.** Drop audio one-shots straight onto the UI (persisted inside DAW sessions via `SampleStore` and lock-free `SampleExchange`), audition and lock any of the last four live hits from the band-selective onset detector (`Full`, `Low`, `Mid`, `High`), `Pin Live` into a permanent user sample, or pick from six RMS-calibrated internal studio hits (`Snare`, `Rim`, `Hat`, `Clap`, `Cowbell`, `Bell`).
- **Single-Clock PSOLA Fusion, Spectral-Matched Stereo Chords & LR4 Mono Sub Anchor.** A 16-voice sub-sample cubic-Hermite PSOLA grain pool shares one phase clock with a harmonic carrier (`Pure`, `Growl`, `Saw`, `Metal`, or live 8-band spectral `Matched`), quadrature stereo `ChordMode` voicings (`Mono`, `Octave`, `5th`, `Minor`, `Major`, `Min7`, `Sus2`), and a 24 dB/oct Linkwitz-Riley mono sub anchor (`subLock`, verified `>= 0.995` L/R correlation below `subSplitHz` even at 200% Width and 100% Space).
- **Shared 23-Model Studio Filter, ADAA2 Drive & Hadamard Space.** Full 23-model filterbank with bidirectional `Fusion Sweep`, analytic RMS-compensated `ADAA2` tanh saturation, flat-magnitude allpass dispersion and air sheen (`Character`), unitary 4x4 Hadamard stereo diffusion (`Space`), smooth dry ducking, and a linked $C^2$ safety ceiling.
- **Playable Mouse-First Stage, Touch Play & WAV/MIDI Drag-Out.** Tactile `FIRE`, `LATCH`, `TOUCH`, `FREEZE`, and `REV` performance pills, direct trajectory handles (`Start`, `Apex x Curve`, `Target Pitch`, `Shift+wheel` Dynamics) over the glowing 30 Hz fusion horizon, click-to-audition transient header, Last-4 Hit History chips (`1`-`4`) + `PIN`, a 2D `Cutoff x Fusion` performance pad with phase-lock ring, instant `WAV ↗` and Beat-1-locked `MIDI ↗` drag-out onto DAW tracks, and six live-preview deck pages verified against the engine by empirical truth tests (`tests/engine/TruthTests.cpp`).
- **Modulation & 100 Factory Presets.** Four Motion modulators, a live `Fusion` trajectory modulator (`0..1` across the 30 Hz threshold), an input/sidechain `Env` follower, MIDI expression (`Key`, `Bend`, `Wheel`, `Slide`, `Pressure`), eight bespoke loudness-balanced performance macros per preset (host parameters 1 to 8), a 32-slot matrix with per-route response curves and `via` scaling, 64-step Undo/Redo, and A/B comparison.

`rc-render` (`tools/render.cpp`) renders any preset over deterministic breakbeat, club house, phonk, and dreamwave phrases offline for listening and quantitative verification.

## Playing the factory bank

The original 36 sounds keep their host program numbers and sound the same with the macros at zero. The first macro still shapes the filter and now brings in a second change as you turn it. Reloading a factory sound can change the way a recorded sweep plays.

The next four categories each add 16 sounds. On each one, turn the first macro to change how the rhythm becomes a note. The seventh brings in a second Motion lane. Try the wheel and pressure, or add your own routes in the four or more empty slots.

- **Stutter** · Hold FIRE on Tin Can Riot and turn Rattle to push a rattling rim into a driven fifth. Release FIRE to stop the roll.
- **Bass** · Play a kick loop through Earthmover. Quake pulls the bass note earlier in the bar and drives it harder.
- **Chords** · Listen to Midnight Ferry over two bars. Wake lets the minor seventh break into separate bell hits sooner and leaves more room around them.
- **Throws** · Feed a short vocal line into Ghost Operator. Dial moves the crest of the pitch arc and sweeps the vowel filter.

## Building

```sh
cd products/hitglide
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

To install into `~/Library/Audio/Plug-Ins` on macOS, configure with `-DRC_INSTALL_PLUGIN=ON`:

```sh
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DRC_INSTALL_PLUGIN=ON
cmake --build --preset dev
```

## Licence

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
