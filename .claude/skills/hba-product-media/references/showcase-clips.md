# Website audio clips (factory/showcase)

Each product card also has six short audio clips, rendered offline from the product's C++ engine by
`factory/showcase` and listed in `web/app/audioManifest.json` with MP3s in `web/public/audio/<slug>/`.

## Re-making a product's clips

- Recipes live in `factory/showcase/clips_<product>.cpp` (`render<Product>Clips`, declared in
  `showcase_common.h`, called from `render_showcase.cpp`, product added to `CMakeLists.txt` with
  `add_subdirectory` (which leaves its plugin and tests off) and its engine library linked).
- `python3 factory/showcase/build_showcase.py --product <slug> --keep-wav <dir>` renders, encodes
  and rewrites only that product's clips and manifest entries. A new product also goes into `SHOWCASE_PRODUCTS`
  in `build_showcase.py` and `factory/quality/native.py` (`test_native.py` checks they match `CMakeLists.txt`). Delete MP3s whose ids changed. Each MP3 must decode at or below -1 dBTP (the script checks).
- Check the WAVs before committing: no level dropouts (RMS per 250 ms), sensible width, and the source audible.
  You can't listen from the desktop app, so the founder's ears are the final check; say so.

## What went wrong before (Prism Vein, PR #110)

The original clips used the engine's built-in demo exciter (`demoAudition`: a neuro reese plus a breakbeat), so
every clip had a break and the lattice voices buried the instrument. The rework:
- Real sources through the engine (Tract Form reese and growl, saw pads, saw fifths, plucks), never `demoAudition`.
- Color ~0.5 and Source (`inHarmMix`) ~0.7, so the dry instrument sits in front of the colour.
- Every note inside the chord the engine is given. With no MIDI held, "MIDI + Keys" uses the preset's
  `chordMask` (bit 0 = C), and several presets' masks don't match their names, so feed held MIDI chords that match
  the clip's harmony. The review caught a pluck whose halo ignored its chords, a "Bb 6/9" with no 9th, and a
  "16-voice" comb (the engine has 12).
- 8 bars at 172 BPM, no gaps, the engine's latency compensated so clips stay on the grid.

`factory/showcase/clips_prism_vein.cpp` is the reference for an effect; `clips_pole_field.cpp` (held long notes)
and `clips_tract_form.cpp` (`renderTractSequence`) for sources.
