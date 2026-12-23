# Website audio clips (factory/showcase)

Each product card also has six short audio clips, rendered offline from the product's C++ engine by
`factory/showcase` and listed in `web/app/audioManifest.json` with MP3s in `web/public/audio/<slug>/`.

## Re-making a product's clips

- Recipes live in `factory/showcase/clips_<product>.cpp` (`render<Product>Clips`, declared in
  `showcase_common.h`, called from `render_showcase.cpp`, product added to `CMakeLists.txt` with
  `add_subdirectory` (which leaves its plugin and tests off) and its engine library linked).
- `python3 factory/showcase/build_showcase.py --product <slug> --keep-wav <dir>` renders, encodes
  and rewrites only that product's clips and manifest entries. A new product also goes into `SHOWCASE_PRODUCTS`
  in `factory/quality/native.py` (`build_showcase.py` imports it from there, and `test_native.py` checks it matches `CMakeLists.txt`). Delete MP3s whose ids changed.
- Every clip's `duration` and `peaks` (64 bars, floored at `PEAK_FLOOR = 8`) are measured from the encoded MP3
  (`read_mp3_peaks`), whether or not the product has a recipe here. For a product without a recipe, put its MP3s under
  `web/public/audio/<slug>/`, add its clip metadata entries to `web/app/audioManifest.json`, and run
  `python3 factory/showcase/build_showcase.py --measure <slug>` (which rewrites only `duration` and `peaks`).
- Before committing any clip or manifest change, run `python3 factory/showcase/build_showcase.py --check <slug>` (or
  `--check` for all products). No CI job has `ffmpeg`, so CI cannot run this check; `web/tests/contracts.test.ts` checks
  only the JSON shape and the floor of 8.
- Check the WAVs before committing: no level dropouts (RMS per 250 ms), sensible width, and the source audible.
  You can't listen from the desktop app, so the founder's ears are the final check; say so.

## What went wrong before (Prism Vein, PR #110)

The original clips used the engine's built-in demo exciter (`demoAudition`: a neuro reese plus a breakbeat), so
every clip had a break and the lattice voices buried the instrument. The rework:
- Real sources through the engine (Tract Form reese and growl, saw pads, saw fifths, plucks), never the demo
  exciter (v1's `demoAudition`, since removed).
- Color about 0.5–0.7, so the dry instrument sits in front of the colour. (v1 also had Source, `inHarmMix`, at
  ~0.7; it is gone.)
- Every note inside the chord the engine is given. With no MIDI held, the chord comes from the preset's four
  slots (v1 used a `chordMask`, and several presets' masks didn't match their names), so feed held MIDI chords
  that match the clip's harmony. The review caught a pluck whose halo ignored its chords, a "Bb 6/9" with no 9th, and a
  "16-voice" comb (the engine has 12).
- 8 bars at 172 BPM, no gaps, the engine's latency compensated so clips stay on the grid.
- Stabs and plucks need a short envelope. `renderHeldNotes` defaults to a 0.12 s attack and a 0.6 s release, so an
  87 ms stab rings about 4 s and fills the gaps an echo or a hall should fill; pass a 3 ms attack and a 0.1 s release.
  End a clip about a bar after its last tail falls below -80 dBFS, not on a fixed two-bar tail.

`factory/showcase/clips_prism_vein.cpp` is the reference for an effect; `clips_pole_field.cpp` (held long notes)
and `clips_tract_form.cpp` (`renderTractSequence`) for sources.

## What Resolvent 2.0's clips taught (HBA-287)

- `LushMpeSynth` plays a tone struck again while its last voice is still releasing on a second voice at an unrelated
  phase, and the two partly cancel: held chords that shared tones dipped 6 dB, in the dry source as much as in the
  clip. Tie common tones over the bar line (`heldChords` in `clips_resolvent.cpp`) and keep stab releases at 0.12 s
  (at 0.2 s every downbeat stab, sharing tones with the stab before it, dropped 7 dB).
- The synth's sub sine sounds every note an octave down; an effect that moves partials treats it as one, so voice a
  chord's moving tone where its sub can move too.
- `masterClip` levels by RMS, and bright clips read 2-4 dB louder in LUFS: measure the MP3s
  (`ffmpeg -af loudnorm=print_format=json`) and set each target so the product's clips sit together (here -13.4 to
  -14.6 LUFS).
- `build_showcase.py` writes the manifest in `studio.json` order; on main nitride and orbit-tension sat the other way round,
  so the rewrite moved them. Put the other products back as they were so the diff touches only yours.
