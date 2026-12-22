# Lumenverb

A playable non-exponential Dark Velvet Noise and 8x8 Kronecker nonlinear shimmer reverb with a modulation matrix, by Human Being Audio.

Lumenverb pairs two acoustic chambers that crossfade smoothly via an equal-power balance: a 128-pulse non-exponential Dark Velvet Noise chamber that morphs from tight exponential decay through flat gated plates to reverse suction swells, and an eight-line coprime Feedback Delay Network coupled by a norm-preserving Kronecker Givens scattering matrix (`hba::dsp::KroneckerScattering8`, `modules/dsp/include/hba/dsp/scattering.h`) with in-loop quadrature shimmer, asymmetric harmonic drive, Doppler-inertia virtual walls, and a passive energy tank (`hba::dsp::PassiveEnergyTank`).

## What it does

- **Dark Velvet Noise chamber.** 128 stratified boxcar pulses evaluated through a drift-free integer prefix-sum circular ring and a two-stage stereo Schroeder micro-diffuser. `Shape` continuously morphs the temporal contour from tight decay (`-100%`) through flat gate (`0%`) to reverse suction swell (`+100%`), `Darkness` scales pulse widths for rate-independent sinc rolloff, and optional tempo sync locks the suction window (`1/16` to `2 Bars`) and pre-delay (`1/64` to `1/4`) to the host transport.
- **8x8 Kronecker FDN, four geometries & Jot Decay Tilt.** Eight delay lines switching smoothly across four acoustic geometries (`Chamber`, `Plate`, `Cathedral`, and just-intonation `Harmonic`), coupled by a 3-stage Givens butterfly scattering matrix (`Diffusion`) with per-line bilinear Jot multiband absorption (`Decay Tilt`), Doppler wall inertia (`Doppler`), quadrature chorus modulation, infinite `Freeze`, and decorrelated stereo shimmer (`+12 st`, `+7 st`, `-12 st`, `Oct+5th`, `Sub+Oct`, with `Spread` micro-detuning) governed by a passive energy tank.
- **Acoustic Choke door, MIDI Door & guardrails.** An automatable raised-cosine `Choke` door — also playable directly from MIDI clips in `Gate` or `Choke` mode (`MIDI Door`) — closes and drains the tank cleanly over `Door` (2–120 ms). `Sub Shield` applies a phase-matched LR4 crossover so stereo low end below `Mono Below` stays mono, and pure-wet `Transient Shield` keeps sharp drum attacks clear of the wet chamber without leaking dry transients on a 100% wet send bus.
- **The pictures are the controls.** The stage and deck draw the Space Envelope (with musical beat gridlines when synced), Darkness boxcar spectrum, 8-line FDN tap map, Jot multiband `Decay EQ` RT60 curve, nonlinear Drive transfer, and wet Tone response straight from `core/include/ap/space.h`. Sine-probe truth tests (`tests/engine/TruthTests.cpp`) hold the wet Tone stage, Jot absorption shelf, and DVN boxcar pulse filter within 0.05 dB of their drawn curves.
- **Modulation & 100 factory presets.** Four Motion modulators, an input/sidechain envelope follower (`Env`) with direct `Duck`, MIDI `Key` (glided), `Bend`, wheel, `Slide` and pressure, eight named macros per preset (host parameters 1 to 8), and a 32-slot matrix with per-route response curves and `via` scaling.
- **Output.** Equal-power dry/wet mix with a session-level `Lock Mix (Send mode)` toggle for return buses, sample-peak input/output meters, ducking and gain-reduction meters, look-ahead peak limiter and ceiling, sample-aligned host bypass, 64-step Undo/Redo and A/B.

`ap-render` (`tools/render.cpp`) renders any preset over deterministic test material offline for listening and measurement.

## Play the factory bank

The first 36 host programs keep their numbers and resting sounds. Each sound has its own first macro. Four new groups add 16 sounds apiece.

- **Drum Rooms** · Run a snare through Chrome Guillotine. Blade moves a gated plate toward a short, driven crack. Rewind pulls the reflections the other way.
- **Pickups** · Leave space after a line in Last Train Home. Depart darkens the swell first, then passes it into a longer, narrower hall.
- **Overtones** · On a piano chord, turn Vitreous in Choir Of Glass to break the smooth tail into bright, close reflections.
- **Transitions** · Feed a clipped stab into Pirate Signal. Turn Detune to bend the room and draw a rough pitch cloud out of the repeats.

On all 64 additions the fourth macro also brings in Mod 2 through the matrix’s Via column. Wheel moves Shape or Decay and Pressure controls Shimmer or Spread. At least four routes stay free on every sound. Recheck existing automation when reloading a factory preset with revised macros.

## Building

```sh
cd products/lumenverb
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```

To install into `~/Library/Audio/Plug-Ins` on macOS, configure with `-DAP_INSTALL_PLUGIN=ON`:

```sh
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DAP_INSTALL_PLUGIN=ON
cmake --build --preset dev
```

## Licence

PolyForm-Noncommercial-1.0.0. See [LICENSE](LICENSE).
