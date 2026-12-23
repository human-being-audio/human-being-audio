# Showcase Audio Clips

The website plays 174 clips: six composed, automated musical examples for each of the 29 products. Every clip is rendered offline from the product's C++20 DSP engine at 48 kHz stereo, encoded to stripped VBR MP3 (`libmp3lame -q:a 2`) in `web/public/audio/<product>/`, and listed with a precomputed 64-bar peak envelope (floored at `PEAK_FLOOR = 8`) measured from that encoded MP3 in `web/app/audioManifest.json`.

`build_showcase.py` regenerates the 66 clips of the eleven products that have composition recipes here (`clips_*.cpp`):

- `livecut-redux/` — 6 clips rendering factory presets through `LivecutEngine`, each moving its macros (`Break 172 Chopper`, `Rush Drop`, `Bounce Climb`, `Tape Stop`, `Filter Sing`, and `Loop Fold` into `Glitch Stutter`).
- `tract-form/` — 6 clips rendered from `tf_engine` (`Dark Techstep Roller` and `Throat Wobble` over a stepper groove, `808 Sub Hammer`, `Talking Vowel Slap`, `West Fold Riff`, and one sustained `Cathedral Sub Drone`).
- `pole-field/` — 6 clips processed by `pf_engine` (`Ocean Phase Halo` long notes, `Parallel Choir` cinema chords, `Break Mangler`, `Razor Comb`, `Envelope Acid Wah`, and `Burg LPC Glass Chamber`).
- `cutline/` — 6 clips rendered from `cl_engine` on Cutline's own kit and stab synth, a 4.0 factory preset each (`Ragga · PLAY Pad`, `Electro · Kick Sweep`, `Afro · Drawn Fill`, `UKG Chord Stab Slicer` on a held Cm9, `Dubstep · Rate and Drop`, and `Darkstep · Density`).
- `torus-glide/` — 6 clips rendered from `tg_engine` (`Sidewinder Neuro Riser`, `Neo-Riemannian Cinema`, `Phrygian Slide Table`, `Velvet Choir Cathedral`, `Risset Eternal Stutter`, and `Möbius Neuro Bass`).
- `strike-body/` — 6 clips synthesized from `sb_engine` (`Neuro Snare Roller`, `Dispersed Laser Zap`, `Studio Brass Pocket`, `Hyperpop Plastic Slap`, `Kirchhoff Anvil Ritual`, and `Chromatic Glass & Toms`).
- `prism-vein/` — 6 clips processed by `pv_engine` with real sources kept up front and no drums, one or two per engine (`Iridescent Reese` and `Chord Glue` through the Lattice, `Silk Strings` and `Growl Pit Roller` through the Comb, `Saw Choir` through the Vocoder, and `Glass Halo Pluck` through Freeze).
- `subprint/` — 6 clips rendered from `ln_engine` (`Obsidian Crown · Gen-3 Strata`, `Poly Strata Choir`, `Glass Freeze · Formant Grain`, `Saw Stack Fuzz · Post-P1`, `Bode Strata Warp · Gen-3`, and `Halftime Strata Ghost`).
- `diptych/` — 6 clips processed by `dp_engine`, a factory preset each with its own macros moving and the engine's latency taken off (`Slow Tide` over held fifths, `Jaw Talk` over a reese, `Sixteenth Gate` over chords, `Tuned Pipe` tracking MIDI notes over a jungle break, `Touch Acid` over a staccato bass, and `Split Decks` over a stepper break).
- `resolvent/` — 6 clips processed by `cn_engine`, one factory preset from each of six categories over a source written in its key, the engine's latency taken off (`Chord Snap` over a reese, `Liquid Fifths` over held chords, `Chord Echo` over stabs, `Strummed Glass` over a mono lead, `Harmonic Lens` over a pad following held bass notes, and `Borrowed Chord` over a drone with chords on the sidechain).
- `sendust/` — 6 clips processed by `rm_engine` with the transport playing and the engine's latency taken off, each source stopping so the repeats ring out (`Spring Dub Chamber` stabs with Feedback past 100 %, `Spring Kick Throw` on a stepper break with Throw and Kick, `Motor Dive Echo` on a lead with Brake, `Reverse Spring Swell` on chords with Spring rising, `Fifth Ladder` plucks climbing the loop, and `Tape Hall Smear` on short stabs with Smear rising).

The other 108 clips come from the remaining 18 products' own renderers. This tool does not rebuild their MP3s and keeps their metadata as it is; `--measure` updates only `duration` and `peaks` from those MP3s:

- `kick-stencil/` — 6 clips rendered by `dt-render` from `dt_engine` (`Neuro Core 172 Stepper`, `Twin-T 808 Halftime`, `Membrane Warehouse Piston`, `UKG Skipper Swing`, `Analog 909 Club Drive`, and `Scalpel F1 Context Groove`).
- `hba-2x9/` — 6 clips rendered from `vl_engine` (`Bode Alien Neuro`, `Uni 4x LFO Swarm`, `Key-Track Riddim Crush`, `Fuzz Stomp Reese`, `Tape Doppler Dub Pad`, and `Mid Drive Acid`).
- `backplane/` — 6 clips rendered by `bn-render` from `bn_engine` (`STN Surgical Sculpt`, `Reese Z-Plane Furnace`, `Snare Wire Rattle`, `Loopback FM Reactor`, `SineFold Harmonic Prism`, and `Master Glue LR4`).
- `phase-weld/` — 6 clips rendered by `cd-render` from `cd_engine` (`Stereo Parting Halo`, `0° Kick–Sub Phase Lock`, `Sympathetic Harmonic Weld`, `Snare Transient Shield`, `DnB Reese Kick Anchor`, and `Master Self De-Mask`).
- `lumenverb/` — 6 clips rendered by `ap-render` from `ap_engine` (`Autonomic Suction`, `Harmonic Halo`, `Club Plate`, `Nonlinear Cathedral`, `Warp Tunnel`, and `Sub-Safe Hall`).
- `peak-mantle/` — 6 clips rendered by `cr-render` from `cr_engine` (`Club Loudness`, `Neuro Snap`, `Sub-Locked OTT`, `Bark Destroyer`, `Laser Chirp`, and `Vocal Air OTT`).
- `hitglide/` — 6 clips rendered by `rc-render` from `rc_engine` (`Neuro F2 Drop`, `Bucephalus Ball`, `Cowbell Drop`, `Club Rim Build`, `Boom Bap Flip`, and `Glass Swell`).
- `hba-g96/` — 6 clips rendered by `ts-render` from `ts_engine` (`Glacial Choir`, `Neuro Voronoi Reese`, `Micro Crystal Loom`, `UKG Velvet Chords`, `Neo-Soul Tines`, and `Dreamwave Cloud`).
- `orbit-tension/` — 6 clips rendered by `co-render` from `co_engine` (`Reese VDP Snarl`, `94 Amens Phaser-DDL`, `Vortex Cycloid Scatter`, `Ducking Warehouse Halo`, `Memphis Cowbell Cavity`, and `Velvet Vortex Cloud`).
- `nitride/` — 6 clips rendered by `hl-render` from `hl_engine` (`Ultraviolet Veil`, `Silver Tines`, `Comb Marimba`, `Liquid Sine Lead`, `Quartic Reese`, and `Dub Quartz Stab`).
- `kymogram/` — 6 clips rendered by `vn-render` from `vn_engine`, each a factory preset with one of its macros moving across the clip (`Jungle Rinse`, `Midnight Reese`, `Garage Chop`, `Juke Stutter`, `Warehouse Stab`, and `Metal Bloom`), levelled to about −14.5 LUFS under a −1.5 dBTP ceiling.
- `vitrelith/` — 6 clips rendered by `vt-render` from `vt_engine` (`Berlin Pipe Stab`, `Sub Vitrelith Reese`, `Rose Crystal EP`, `Stretched Latex Snap`, `Bowed Crystal Cathedral`, and `Cyber Cello MPE`).
- `hba-3x12/` — 6 clips rendered from its engine (`Night Ferry`, `Triptych`, `Glass Orchard`, `Satin Sub`, `Catapult`, and `Kingfisher`).
- `isotidal/` — 6 clips rendered from its engine (`Tidal Glass`, `Pressure Hull`, `Felt and Wire`, `Humming Wires`, `Meteor Shower`, and `Snarling Dog`).
- `varactor/` — 6 clips rendered from its engine (`Berlin Warehouse 16`, `Vactrol Bongo Poly`, `Acid 303 Squelch`, `Rubber Vactrol Funk`, `JP Feedback Shredder`, and `Velvet Dub Chord Seq`).
- `hatflux/` — 6 clips rendered from its engine (`MPE Palm Catch`, `Tight Club Ticker`, `Dry Studio B20`, `MPE Skipping Wire`, `Acid Bandpass Needle`, and `Brushed Vinyl Velvet`).
- `kindred/` — 6 clips rendered from its engine (`Pressure Breaks`, `Glass Current`, `Dusty Bap`, `Grain Cloud`, `Spectral Metal`, and `Additive Bells`).
- `afterbar/` — 6 clips rendered outside this tool (`Night Relay`, `One key`, `Lift`, `Leave space`, `Push the beat`, and `Into threes`).

## Regenerating

```bash
python3 factory/showcase/build_showcase.py
python3 factory/showcase/build_showcase.py --product strike-body
python3 factory/showcase/build_showcase.py --keep-wav /path/to/dir
python3 factory/showcase/build_showcase.py --measure [slug]
python3 factory/showcase/build_showcase.py --check [slug]
```

Requires `cmake`, a C++20 compiler, and `ffmpeg` with `libmp3lame` (`--measure` and `--check` need only `ffmpeg`). Dependencies are cached in `CPM_SOURCE_CACHE` (default `$HOME/.cache/CPM`).

The script configures and builds `studio-showcase` in `factory/showcase/build`, renders float WAVs and a `raw-manifest.json` to a temporary directory, encodes each clip with ffmpeg (`--jobs` sets the worker count, default up to 8), measures `duration` and `peaks` from the encoded MP3 (`read_mp3_peaks`), and rewrites the manifest in `studio.json` product order.

- `--product <slug>` rebuilds one of the eleven products above and leaves every other manifest entry alone. Any other slug is rejected.
- `--keep-wav <dir>` renders the WAVs into `<dir>` and keeps them for listening checks.
- `--measure [slug]` decodes existing MP3s for all manifest products (or one `<slug>`) and rewrites only `duration` and `peaks`, preserving product order, clip order and every other field. For a product without a recipe here, place its MP3s under `web/public/audio/<slug>/`, add its clip metadata entries (`id`, `title`, `tag`, `bpm`, `key`, `note`, `src`, placeholder `duration`/`peaks`) to `web/app/audioManifest.json`, and run `python3 factory/showcase/build_showcase.py --measure <slug>`.
- `--check [slug]` decodes existing MP3s for all manifest products (or one `<slug>`) and exits non-zero if any entry's `duration` or `peaks` differs, printing the `--measure` command to fix it.

`PEAK_FLOOR = 8` in `build_showcase.py` is the canonical floor for manifest bars (enforced for every product by `web/tests/contracts.test.ts`); `web/app/showcase/draw-spectrum.ts` keeps a matching defensive `0.08` floor at render time.

Each rendered clip is mastered to a −2 dBTP ceiling before encoding (`masterClip` in `showcase_sources.cpp`), and each encoded MP3 must measure at or below −1 dBTP after decoding or the run fails.

## Files

| File | Purpose |
| --- | --- |
| `build_showcase.py` | Build, render, encode and manifest update. |
| `CMakeLists.txt` | Engine-only build of the eleven products (no JUCE, Visage or tests) into `studio-showcase`. |
| `render_showcase.cpp` | `studio-showcase <repo-root> <out-wav-dir> [product]`: runs the recipes and writes `raw-manifest.json`. |
| `clips_<product>.cpp` | The six composition recipes for one product. |
| `showcase_common.h`, `showcase_sources.cpp` | Shared sources (drum kit, synth voices), mastering and WAV output. |

CI compiles `studio-showcase` in the factory job but does not render, and no CI job installs `ffmpeg`, so `--check` is run locally (and as a step of the `hba-product-media` skill) rather than in CI. `SHOWCASE_PRODUCTS` in `factory/quality/native.py`, which `build_showcase.py` reads, must name the same products as `CMakeLists.txt`; `factory/quality/test_native.py` checks this.
