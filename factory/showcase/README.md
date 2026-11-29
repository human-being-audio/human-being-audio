# Showcase Audio Clips

All 60 clips (6 composed, automated musical examples per plugin) are rendered offline directly from the ten C++20 DSP engines in this repository at 48 kHz stereo and encoded to stripped VBR MP3 (`libmp3lame -q:a 2`) alongside precomputed 64-bar peak envelopes in `web/app/audioManifest.json` (served from `web/public/audio/`). `build_showcase.py` regenerates the 42 clips of the seven products below that have composition recipes; the Lineage, Datum and Ligature clips come from those products' own renderers (`ln-render`, `dt-render`, `lg-render`).

- `livecut-redux/` — 6 clips driven through `LivecutEngine` (`CutProc11`, `Rush`, `Bounce`, `Tape` stops, `Filter`/`Suction`, and `Loops`/`Glitch`).
- `tract-form/` — 6 clips rendered from `tf_engine` (`Dark Techstep Roller` and `Throat Wobble` over a stepper groove, `808 Sub Hammer`, `Talking Vowel Slap`, `West-Coast Buchla`, and one sustained `Cathedral Sub Drone`).
- `pole-field/` — 6 clips processed by `pf_engine` (`Ocean Phase Halo` long notes, `Parallel Choir` cinema chords, `Amen Mangler`, `Razor Comb`, `Envelope Acid Wah`, and `Burg LPC Glass Chamber`).
- `cutline/` — 6 clips from the Cutline 3 drum grid, performance pad and MIDI Slicer, including Strike Body articulation and a Tract Form bass line.
- `torus-glide/` — 6 clips rendered from `tg_engine` (`Sidewinder Neuro Riser`, `Neo-Riemannian Cinema`, `Phrygian Slide Table`, `Velvet Choir Cathedral`, `Risset Eternal Stutter`, and `Möbius Neuro Bass`).
- `strike-body/` — 6 clips synthesized from `sb_engine` (`Neuro Snare Roller`, `Dispersed Laser Kick`, `Studio Brass Pocket`, `Hyperpop Plastic Slap`, `Kirchhoff Anvil Ritual`, and `Chromatic Glass & Toms`).
- `lineage/` — 6 clips rendered from `ln_engine` (`Velvet Analog Reese`, `Strata Velvet Loop`, `Reverse Riptide Strata`, `Neuro Formant Crawler`, `TZFM Mercury Whip`, and `Halftime Strata Ghost`).
- `datum/` — 6 clips synthesized from `dt_engine` (`Neuro Core 172 Stepper`, `Twin-T 808 Halftime`, `Membrane Warehouse Piston`, `UKG Skipper Swing`, `Analog 909 Club Drive`, and `Scalpel F1 Context Groove`).
- `prism-vein/` — 6 clips processed by `pv_engine` with real sources kept up front and no drums (`Iridescent Reese`, `Silk Pad Colour`, `Razor Comb Roller`, `Lush Saw Halo`, `Glass Freeze Pluck`, and `Soothe Growl Polish`).
- `ligature/` — 6 clips rendered by `lg-render` from `lg_engine` through the Studio sound (Torus Glide, Lineage, Strike Body and Datum voices), five of them launching or holding a bridge into a new key (`Neon Pivot · Backdoor`, `Sunday Hands · Common Tone`, `Pole Star · Hexatonic Pole`, `Obsidian Drop · Neapolitan`, `Dub Pressure · Held Slam`, and `Honey Turnaround · Verse`).

## Regenerating

```bash
python3 factory/showcase/build_showcase.py
python3 factory/showcase/build_showcase.py --product strike-body
```

Requires `cmake`, a C++20 compiler, `ffmpeg` with `libmp3lame`, and `CPM_SOURCE_CACHE` (defaults to `$HOME/.cache/CPM`).

The showcase tool currently rebuilds the seven products with composition recipes (or a single product when `--product <slug>` is passed). It preserves the existing Lineage, Datum and Ligature manifest entries. Each newly encoded clip must measure at or below −1 dBTP after decoding.
