# Four listening studies

To reproduce the original recordings, [use the pinned studio revision](../README.md#reprinting-the-original-audio). Generate the labelled MIDI downloads with `parts.py` in the current checkout.

Run from `film/` with CMake 3.25+, Ninja, C++20 and the film Python environment from `music/requirements.txt`. The build uses `music/perform.cpp`, `series/instruments/engine.cpp` and `series/effects/insert.cpp` with this checkout’s engines and factory presets.

```sh
cmake -S learn/audio -B build/learn/audio/bin -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/learn/audio/bin --parallel 4 --target print-instrument perform insert
.venv/bin/python learn/audio/loops.py
.venv/bin/python learn/audio/backing.py
.venv/bin/python learn/audio/practice.py
.venv/bin/python learn/audio/parts.py
(cd ../web && npx oxfmt lib/practice-charts.json)
.venv/bin/python -m unittest discover -s learn/audio
```

`loops.py` accepts individual slugs. The test checks all four renders. Each version is 268,800 stereo samples at 48 kHz, four bars at 1200/7 BPM. A quarter note lasts 350 ms. Play from a common sample position and crossfade when switching versions.

- `web/public/learn/<slug>/audio/` holds the three introductory takes, three challenge takes and one shared accompaniment as 16-bit FLAC files.
- `film/build/learn/audio/<slug>/` holds 24-bit WAVs for the edit and `timing.json` for Blender. Cutline uses velocities per sixteenth note. The other scores use quarter notes and MIDI pitch numbers. Lumenverb also writes three aligned wet stems. The direct path passes through Sub Shield, so the subtraction uses a separate Mix 0 render and Lumenverb’s equal-power law.

Edit the score and parameter changes in `loops.py` and regenerate the corresponding visuals and lesson after changing them.

| Study | Source | A | B | C |
| --- | --- | --- | --- | --- |
| Pole Field | Subprint Velvet Analog Reese, held G1 through Ocean Phase Halo | Phase Razor at X 0, Y 0, Z 0 | X 100% | X 50% with Mod 1 at full depth spanning both ends, synced sine at 270° over one bar |
| Tract Form | G1 pulses on Throat Formant, Formant mode, Sub bypass 100% | Sub alone | Body 84% at X 0 | Same Body, X moves between u and a |
| Cutline | Darkstep kit with a new two-bar grid | Density 0%, Core | Density 100%, Groove ghosts and Detail hats | Two-beat fill every four bars, starting at 4.9 s |
| Lumenverb | HBA-2X9 Sine Fold Keys with Strike Body Liquid Rim Snare through Breathing Vault | Dry | Mix 56%, Decay 500 ms | Mix 56%, Decay 4.6 s |

The effect comparisons are loudness matched. Tract Form and Cutline share a fixed gain across each trio to preserve the sub and core beat. Pole Field and Lumenverb run through a pre-roll and blend into it at the loop boundary.


## Studio playback

Run `backing.py` on its own to replace just the four `backing.flac` files. In a DAW, align the backing and any one take at sample zero. Leave both at unity and put a fixed 0.74 gain (−2.62 dB) on the stereo sum. Keep that gain when soloing a take. Fade the backing in and out while both loops continue to run.

- Pole Field plays over Cutline drums.
- Tract Form adds syncopated HBA-2X9 chords to the same Cutline groove.
- Cutline plays over Tract Form bass and HBA-2X9 chords.
- Lumenverb uses Tract Form bass and Cutline kick and hats. The snare stays on the lesson track.

The accompaniment uses Cutline’s Darkstep kit, Tract Form’s Warm Analog Sub and HBA-2X9’s Trance Pluck Arp. Cutline and Lumenverb leave the last two beats unaccompanied so you can hear the fill or reverb tail.

## Rebuild the studio challenges

`practice.py` renders the three additional takes per chapter and writes `web/lib/practice-charts.json`. The diagrams use the modulation phases, note offsets, resolved drum lanes and measured stereo RMS of the last bar of the Lumenverb recordings. Format the generated JSON with the web project's oxfmt as above. The player starts these takes with the same backing and gain as the introductory examples, with the backing audible by default. A retry permutes the take order while playback continues.

`parts.py` writes one four-bar MIDI file per chapter at 1,000 ticks per quarter and 350,000 microseconds per beat. Set the session to 171.43 BPM if the host ignores the embedded tempo. Place a part alongside its matching backing file at bar one.

| Chapter | Compare | MIDI part |
| --- | --- | --- |
| Pole Field | The same two-beat sine at 270°, 0° and 180° against the snare | Subprint plays one held G, MIDI 31 |
| Tract Form | Bass starts on the kick, two sixteenths later or one sixteenth later. Note endings stay put. | The first bass take, with ten notes |
| Cutline | Full kit, main kick retained, and main kick with two final rests | Second take as a General MIDI drum reference on channel 10. Kick 36, ghost 37, snare 38 and hats 42 |
| Lumenverb | 4.6 s at 78% and 32% Mix, then 0.5 s at 78% | Six HBA-2X9 chords only. The rendered examples add a Strike Body snare |
