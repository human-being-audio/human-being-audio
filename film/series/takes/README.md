# Editor performances

Each session has three 11.2-second editor takes. Most use separate Ableton Live 12 recordings. The native Tract Form and Sendust takes use the notes or audio and automation from the score.

Run from `film/` with Python 3.12, FFmpeg and ffprobe. A prepared media folder is enough to check the edit. To recut, use the production Mac with VideoToolbox, the full repository and the original capture cache.

```sh
python3 series/takes/takes.py --check
python3 series/takes/takes.py kick-stencil lumenverb
python3 series/takes/takes.py
python3 -m unittest discover -s series/takes
```

The last render command processes the whole collection. Output goes to `public/sessions/<slug>/` as three numbered MP4s and, for a still detail, `detail.webp`. Running the command replaces those files. Use `--work` for a copy of `~/.cache/hba-media/work`.

For Live takes in `cuts.json`, `xy` is the editor’s top left in the original 5120×2880 recording. `focus` is the detail rectangle in 2560×1600 editor pixels, as left, top, width, height. `detail` is a filename in the galleries at the commit `takes.py` names as `GALLERIES`, so a new gallery leaves the films as they are. For a film with newer takes, name a commit whose gallery shows the same editor. The three shots are in musical chapter order. `onset` is bar one in video seconds, measured with the HBA product media capture tools using the take’s configured first sound and audio/video offset. `bar` selects the first of eight bars at 172 BPM. Picture stretches to 42 frames per bar. The script checks the recording hash before processing and exports silent 30 fps H.264 in Rec. 709. Check the editor bounds, control labels and movement before accepting a new recording.

For Sendust, restore `~/Movies/HBA - Remanence Dub/Source/Capture` to `film/build/dub-capture` and run `.venv/bin/python series/takes/takes.py --work build/dub-capture sendust` from `film/`. The capture folder includes the native recorder and instructions to generate fresh performances. Verify their frame logs and hashes before changing `cuts.json`. An object in `detail` reuses the specified shot from its zero-based `trim` frame for the 84-frame close-up. Keep that bar aligned with the same audio in the groove.
