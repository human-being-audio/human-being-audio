# Nitride

Polyphonic wavetable, thru-zero linear FM, and dual nonlinear-filter synthesizer (`VST3`, `AU`, `CLAP`, `Standalone`).

## Highlights
- **32 Band-Limited Wavetables & Phase/Amplitude Modifiers:** 12 polyphonic, mono, legato, MPE, and polyphonic-aftertouch voices with 32 mip-mapped 16-frame wavetables in the Original and Contrast banks (1024 samples per frame, 4-point cubic Hermite interpolation, spanning classic waveforms, glass, tines, organ, formant choir, brass, resonant sweeps, plucks, bells, reeds, sub folds, transwaves, and liquid metal), five hardware-inspired modifiers (`PhaseBend`, `HardSync`, `WaveWrap`, `EdgeXOR`, `Tilt`), and equal-power stereo unison (`1`, `2`, `3`, `5`).
- **Thru-Zero Linear FM, Ring Mod & Strike Exciters:** Dedicated Oscillator B (`Sine`, `Triangle`, `Saw`, `Pulse`, `Soft Bell`, `Formant`, `Feedback`, `Super 3`) with harmonic ratio or semitone tuning, pitch-stable thru-zero linear FM, balanced ring modulation, self-feedback, and six acoustic/digital Strike transient exciters (`Tine`, `Mallet`, `Pluck`, `Breath`, `Bow`, `LFSR Air`).
- **Dual Nonlinear Filters & Inter-Stage ADAA1 Shaper:** Ten exact small-signal-verified topologies (`Sine LP 24`, `Comp LP 24`, `Edge LP 24`, `Morph 12`, `Diode 18`, `Phase Warp`, `Comb+`, `Comb-`, `BP 24`, `HP 24`) in `Series`, `Parallel`, `Split`, or `Cross-FB` routing, paired with five antiderivative-antialiased inter-stage shapers (`Clean`, `Quartic`, `Cubic`, `WaveWrap`, `SineClip`), audio-rate Filter 1 FM, and a clean pitch-locked sub anchor under HIIR `1×`/`2×`/`4×` oversampling (`ON RENDER` supported).
- **Playable Prism Stage & Stereo Space:** Drag directly across the 3D Wavetable Crystal Ribbon (drag Y for Wave Pos, X for Warp, Shift + X for Thru-Zero FM, wheel for wavetable), turn on `Touch` to audition notes or chords with your mouse (`Touch` / `Hold` / `WAV` stem drag-out), drag dual pole orbs across the analytical Dual Filter Refraction spectrum, and polish with a 3-phase Symphonic Ensemble, 6-stage Stereo Phaser, and 8-tap Hadamard Crystal Echo.
- **Modulation & Workflow:** 107 curated factory presets across 8 categories with 8 level-compensated performance macros each, 48-slot via-scaled modulation matrix with per-route response maps, 4 drawable Motion lanes, level-bounded `Mutate`, MIDI CC Learn, Undo/Redo, and A/B compare.

## Presets and WAV export

Nitride reads and writes version 2 preset files with an explicit Original or Contrast bank. Older files that omit the bank are rejected on load and import. Existing DAW sessions still open. The larger wavetables restore upper harmonics, so recalled sounds can be slightly brighter.

WAV drag-out keeps the release and echo for up to eight seconds after the keys lift. The last 20 ms fade to silence. If the tail exceeds eight seconds, the fade lasts half a second.

## Building
```bash
cd products/nitride
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```
