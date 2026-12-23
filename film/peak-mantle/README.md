# Peak Mantle walkthrough

An eight-minute walkthrough recorded in Ableton Live 12, published at <https://youtu.be/g22r5CwM42E>.

| File                    | What it does                                                                                          |
| ----------------------- | ----------------------------------------------------------------------------------------------------- |
| `script.txt`            | The narration as it was read, one cue a line                                                          |
| `score.py`              | The whole edit. Writes the mix, the captions and `film.json`, and measures every graphic's numbers    |
| `land.py`               | Turns the recordings into the block landscapes: how tall each rod is and how it glows, frame by frame |
| `scene.py`              | Draws a landscape in Blender                                                                          |
| `../src/PeakMantle.tsx` | Plays `film.json`, with the graphs in `PeakMantleGraphs.tsx`. Its entry is `peak-mantle.tsx`          |
| `finish.sh`             | Renders the picture in 4K, then writes the YouTube master, the smaller copies, the captions and stems |
| `YouTube.txt`           | The title, description and chapters                                                                   |

The takes, the narration and the renders stay out of Git, in `~/Movies/HBA - Peak Mantle Walkthrough/Source` on the
production Mac. That folder is a complete work folder, so the film rebuilds from it without Live or ElevenLabs:

```bash
export W="$HOME/Movies/HBA - Peak Mantle Walkthrough/Source"
cp -cR "$W/public/" public/
uv run --isolated --python 3.12 --with-requirements music/requirements.txt peak-mantle/score.py
V=~/Movies/New\ Cut bash peak-mantle/finish.sh
```

It holds:

- `pub/`: each take cut to bar 1, as the plug-in's window, Live's window and Live's sound
- `voice/`: the read, its cues and when each word is said
- `stems/`: the audio on each Live track
- `probe/`: Peak Mantle's engine playing the same moves offline, for the graphs that need its meters or its exact output
- `land/`: each landscape's numbers
- `public/`: the media the picture plays

To redraw a landscape, draw its frames and encode them:

```bash
blender -b --factory-startup -P peak-mantle/scene.py -- why1   # or open, title, why2, why3, chirp, outro
ffmpeg -framerate 30 -i "$W/land/why1/%04d.png" -vf scale=out_color_matrix=bt709 -c:v libx264 -preset fast -crf 12 \
  -g 15 -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv public/pm/land-why1.mp4
```

Every take is 171.43 BPM, so a bar is 1.4 s and 42 frames, and cuts sit on bar lines with nothing to round.

- **Run `land.py` only for a new cut.** `title` and `outro` were drawn from renders of 1.0.6. `land.py` now makes them
  from the 1.1.0 renders in `probe/`, which differ slightly.
- **The read says "click the wrench".** Live opens the window by itself, so `score.py` cuts those words. It cuts at the
  quietest moment near each word, as the aligner's times can be 0.1 s late.
- **Recording needs the archive's own scripts.** The Live sets, the takes' capture and the narration's first cuts are in
  `Source/tools` and `Source/cfg`, with paths that point at the production Mac.
- **On macOS 27 the browser Remotion downloads can hang.** Name another Chrome in `BROWSER` for `finish.sh`.
