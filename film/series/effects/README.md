# Eleven effect scores

From `film/`, with CMake 3.25+, Ninja, a C++20 compiler and the Python environment from `music/requirements.txt`, run

```sh
cmake -S series/effects -B build/effects -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/effects --parallel 4 --target perform insert
.venv/bin/python series/effects/score_fx.py
.venv/bin/python series/effects/test_score_fx.py
```

Pass one or more slugs to `score_fx.py` to replace only those tracks, e.g. `score_fx.py lumenverb backplane`. The full test reads all eleven finished files. Each `public/sessions/<slug>/music.wav` is a stereo 24-bit master at 48 kHz. Rebuild that episode's mix and motion data after changing music.

## Editing the sessions

- `score_fx.py` contains the scores. Each `Song` in `SONGS` specifies a MIDI root, four chord offsets in semitones, instrument presets, a melody as beat and pitch-offset pairs, kick patterns in hexadecimal sixteenth-note positions per bar, drum timbres, swing in beats and optional half-time feel. `voicings` supplies the intervals above each root. `instruments` and `rhythm` play these parts.
- `CUTS` selects the factory patches and parameter edits for the standard arrangements. Filenames resolve under `products/<slug>/presets`. The engines read their own preset formats. Livecut Redux's optional Repeat Decay parameter is set in `play`. `render` chooses the dry sources and recombines the processed parts. Update `chapters.json` with matching copy and keep the three takes in sync with the episode editor.
- The source notes and rhythms were written for these films. `../../music/perform.cpp` renders the Kick Stencil and Strike Body kit, Subprint bass, HBA-2X9 harmonies and leads, the Tract Form sub for Phase Weld, Lumenverb and Livecut Redux. `insert.cpp` runs the other nine effects with their modulation routes, compensates latency, and drives Phase Weld's sidechain and Prism Vein's MIDI. It freezes Endless Cloud halfway through and drives Sendust with the same automation as its native editor capture. Playback comes from the local DSP engines, independently of the Live footage.
- On the standard grid each beat lasts 16,800 samples. Bars 0–4 introduce the groove. Each eight-bar solo at bars 4, 12 and 20 plays the same input for four bars dry and four bars processed with loudness matching. Phase Weld keeps its second track audible in both passes. Bars 28–36 bring back the arrangement, with a separate eight-bar master-bus variation for Peak Mantle. The last four bars leave a Lumenverb tail for the spoken signature.

## Sendust

Run `.venv/bin/python series/effects/score_fx.py sendust` after building the two hosts, then `.venv/bin/python -m unittest discover -s series/effects -p test_dub.py`. The test measures the repeats and the gaps in the finished music.

In [dub.py](dub.py) each grid step is an eighth note at 600/7 BPM. The insert host reads `beatSamples` as the length of a quarter note. This score sends 33,600 samples. Blind Corner and the other sessions send 16,800. Strike Body plays the side stick, snare and hats, Kick Stencil the kick and Subprint the bass. [upstroke.py](upstroke.py) models four picked strings and a clean amp for the D minor and C chords. The three `CUTS` entries name custom variations on Quarter Dub Send. Keep the unsynced tap time equal to the selected division at this tempo so both readouts agree.

The first two inserts have one active head and zero feedback. The third opens the send for 280 ms around beat three with 24% feedback. Edit the throw positions in `comparisons`. The groove borrows one guitar reply in bar one and the processed snare phrase in bars two and three. Keep the bass clear of each first repeat.

The score writes stems, numbered stereo inputs, presets, automation and reference output to `build/dub`. Automation rows contain a sample position aligned to 64 samples, a parameter key and its raw value. After a performance change, recapture the matching editor takes before rendering the film.
