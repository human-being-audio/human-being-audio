# Four listening studies

Run from `film/` with CMake 3.25+, Ninja, C++20 and the film Python environment from `music/requirements.txt`. The build uses `music/perform.cpp`, `series/instruments/engine.cpp` and `series/effects/insert.cpp` with this checkout’s engines and factory presets.

```sh
cmake -S learn/audio -B build/learn/audio/bin -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/learn/audio/bin --parallel 4 --target print-instrument perform insert
.venv/bin/python learn/audio/loops.py
.venv/bin/python learn/audio/backing.py
.venv/bin/python learn/audio/test_loops.py
```

`loops.py` accepts individual slugs. The test checks all four renders. Each version is 268,800 stereo samples at 48 kHz, four bars at 1200/7 BPM. A quarter note lasts 350 ms. Play from a common sample position and crossfade when switching versions.

- `web/public/learn/<slug>/audio/` holds the three takes and one shared accompaniment as 16-bit FLAC files.
- `film/build/learn/audio/<slug>/` holds 24-bit WAVs for the edit and `timing.json` for Blender. Cutline uses velocities per sixteenth note. The other scores use quarter notes and MIDI pitch numbers. Aperture also writes three aligned wet stems. The direct path passes through Sub Shield, so the subtraction uses a separate Mix 0 render and Aperture’s equal-power law.

Edit the score and parameter changes in `loops.py` and regenerate the corresponding visuals and lesson after changing them.

| Study | Source | A | B | C |
| --- | --- | --- | --- | --- |
| Pole Field | Lineage Velvet Analog Reese, held G1 through Ocean Phase Halo | Phase Razor at X 0, Y 0, Z 0 | X 100% | X 50% with Mod 1 at full depth spanning both ends, synced sine at 270° over one bar |
| Tract Form | G1 pulses on Throat Formant, Formant mode, Sub bypass 100% | Sub alone | Body 84% at X 0 | Same Body, X moves between u and a |
| Cutline | Darkstep kit with a new two-bar grid | Density 0%, Core | Density 100%, Groove ghosts and Detail hats | Two-beat fill every four bars, starting at 4.9 s |
| Aperture | Valence Sine Fold Keys with Strike Body Liquid Rim Snare through Breathing Vault | Dry | Mix 56%, Decay 500 ms | Mix 56%, Decay 4.6 s |

The effect comparisons are loudness matched. Tract Form and Cutline share a fixed gain across each trio to preserve the sub and core beat. Pole Field and Aperture run through a pre-roll and blend into it at the loop boundary.


## Studio playback

Run `backing.py` on its own to replace just the four `backing.flac` files. In a DAW, align the backing and any one take at sample zero. Leave both at unity and put a fixed 0.74 gain (−2.62 dB) on the stereo sum. Keep that gain when soloing a take. Fade the backing in and out while both loops continue to run.

- Pole Field plays over Cutline drums.
- Tract Form adds syncopated Valence chords to the same Cutline groove.
- Cutline plays over Tract Form bass and Valence chords.
- Aperture uses Tract Form bass and Cutline kick and hats. The snare stays on the lesson track.

The accompaniment uses Cutline’s Darkstep kit, Tract Form’s Warm Analog Sub and Valence’s Trance Pluck Arp. Cutline and Aperture leave the last two beats unaccompanied so you can hear the fill or reverb tail.
