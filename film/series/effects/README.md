# Eleven effect scores

From `film/`, with CMake 3.25+, Ninja, a C++20 compiler and the Python environment from `music/requirements.txt`, run

```sh
cmake -S series/effects -B build/effects -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/effects --parallel 4 --target perform insert
.venv/bin/python series/effects/score_fx.py
.venv/bin/python series/effects/test_score_fx.py
```

Pass one or more slugs to `score_fx.py` to replace only those tracks, e.g. `score_fx.py aperture bench`. The full test reads all eleven finished files. Each `public/sessions/<slug>/music.wav` is a stereo 24-bit master at 48 kHz. Rebuild that episode's mix and motion data after changing music.

## Editing the sessions

- `score_fx.py` contains the scores. Each `Song` in `SONGS` specifies a MIDI root, four chord offsets in semitones, instrument presets, a melody as beat and pitch-offset pairs, kick patterns in hexadecimal sixteenth-note positions per bar, drum timbres, swing in beats and optional half-time feel. `voicings` supplies the intervals above each root. `instruments` and `rhythm` play these parts.
- `CUTS` selects three factory patches per effect, plus deliberate parameter edits. Filenames resolve under `products/<slug>/presets`. The engines read their own preset formats. Livecut Redux's optional Repeat Decay parameter is set in `play`. `render` chooses the dry sources and recombines the processed parts. Update `chapters.json` with matching copy and keep the three takes in sync with the episode editor.
- The source notes and rhythms were written for these films. `../../music/perform.cpp` renders the Datum and Strike Body kit, Lineage bass, Valence harmonies and leads, the Tract Form sub for Conduit, Aperture and Livecut Redux. `insert.cpp` runs the other nine effects with their modulation routes, compensates latency, and drives Conduit's sidechain and Prism Vein's MIDI. It freezes Endless Cloud halfway through and brakes Motor Dive Echo on beats 12–14. Playback comes from the local DSP engines, independently of the Live footage.
- Each beat lasts 16,800 samples. Bars 0–4 introduce the groove. Each eight-bar solo at bars 4, 12 and 20 plays the same input for four bars dry and four bars processed with loudness matching. Conduit keeps its second track audible in both passes. Bars 28–36 bring back the arrangement, with a separate eight-bar master-bus variation for Crestline. The last four bars leave an Aperture tail for the spoken signature.
