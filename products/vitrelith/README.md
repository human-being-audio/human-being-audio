# Vitrelith

Polyphonic physical-modeling, VPM, and formant-exciter synthesizer (`VST3`, `AU`, `CLAP`, `Standalone`).

## Highlights
- **Hybrid Physical Exciter & VPM Carrier:** 12 polyphonic, mono, legato, MPE, and polyphonic-aftertouch voices combining six physical exciters (`Mallet`, `Pick`, `Bow`, `Breath`, `Scrape`, `Click`) with unvoiced formant noise, four pitch-stable VPM topologies (`VPM Fold`, `Feedback Osc`, `Ring Sync`, `Cross Phase`) with harmonic ratio lock and equal-power stereo unison (`1`, `2`, `3`, `5`), and a clean pitch-locked sub anchor.
- **Dispersive Waveguide & 16-Mode Modal Body:** Six phase-delay-compensated waveguide models (`Pluck String`, `Bowed String`, `Open Bore`, `Brass Lip`, `Single Reed`, `Metal Tube`) accurate within 1 cent across C1–C6 under dispersion and damping, coupled to eight 16-mode 2D modal materials (`Glass Plate`, `Steel Sheet`, `Hollow Wood`, `Marimba Bar`, `Stretched Latex`, `Quartz Rod`, `Bowed Bell`, `Chladni Plate`) in `Series`, `Parallel`, `Coupled`, or `Split` routing.
- **3-Band Formant Skirt, Nonlinear Sculpt Filter & Glide Chamber:** Exact-response 3-band formant skirt cavity and seven small-signal-verified post-filters (`Clean LP 24`, `Warm LP 24`, `Scream LP 18`, `Morph 12`, `BP 24`, `HP 24` and `Notch`, or `Bypass`) with ADAA2 asymmetric stage saturation under `1×`/`2×`/`4×` HIIR polyphase oversampling (`ON RENDER` supported), feeding a 6-tap Early Room and 4-line Hadamard Glide Diffusion Tank.
- **Playable Acoustic Stage & 4-Lane Free EG:** Drag directly across the 3D Vitrelith Waveguide and Chladni Plate as a pure XY modulation pad while playing MIDI keys (Strike Position, Force, and `Shift + drag` Dispersion), enable `TOUCH` to audition notes on press or click `HOLD` for an independent latched chord (`WAV` stem drag-out included), record and draw four tempo-synced Free EG gesture lanes (`One-Shot`, `Loop`, `Ping-Pong`), and sculpt continuously with 1-gesture `MORPH`.
- **Modulation & Workflow:** 100 factory presets across twelve categories (including 16 1-, 2-, and 4-bar tempo-synced `Sequences`) with eight level-compensated performance macros each, a 48-slot via-scaled modulation matrix with per-route response maps, four drawable Motion lanes, level-bounded `Mutate`, MIDI CC Learn, Undo/Redo, and A/B compare.

## Playing the new banks

| Host programs | Bank | First gesture |
| --- | --- | --- |
| 75–81 | Glass | Play a syncopated chord on **Phantom Tines**. Turn **Chisel** to lower the filter as the quartz body rises a fifth and the oscillator adds sidebands. |
| 82–87 | Bowed | Overlap two low notes on **Cello In The Wall**. Raise **Scrape** to open the filter and roughen the bow. Slide moves the body material. |
| 88–94 | Voices | Hold a chord on **Paper Cathedral**. **Chant** moves the vowel and lifts the formants into a longer trail of breath. The wheel deepens the vowel motion. |
| 95–100 | Machines | Play short, uneven hits on **Diving Bell**. **Dive** spreads the overtones and feeds more of the sound into a chamber pitched down an octave. |

The original 74 host programs retain their order and starting sounds. Reloading a factory preset brings in its new response curves and routing. Check existing macro automation when replacing a sound in a session. Each patch leaves at least four matrix slots open.

## Building
```bash
cd products/vitrelith
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev
```
