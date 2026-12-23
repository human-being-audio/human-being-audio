# Kindred walkthrough

An eight-minute walkthrough recorded in Ableton Live 12. Every sound in it comes from Live's own one shots.
Tracked as HBA-555.

| File                 | What it does                                                                                           |
| -------------------- | ------------------------------------------------------------------------------------------------------ |
| `script.json`        | The narration, one cue a line                                                                          |
| `voiceover.py`       | Prints the text to read, and cuts the read back into its lines                                         |
| `scenes.py`          | Writes the Live sets the takes are recorded from, through `live_set.py`                                |
| `sorting.py`         | The three Blender shots, placed from the plug-in's own map                                             |
| `edit.py`            | Times the shots from the narration and writes `cut.json`. Holds where each press landed in the takes   |
| `../src/Kindred.tsx` | Plays `cut.json`, and draws the pointer                                                                |
| `mix.py`             | Mixes the takes and the narration, and writes the captions                                             |
| `finish.sh`          | Renders the picture, then writes the film, the instrumental, the stems, the captions and the thumbnail |

Takes, renders and the narration stay in a work folder outside the repository. The work folder holds:

- `takes/`: each take as `.mov` and `.wav`, with 30 fps copies in `public/kindred/`
- `map.json`: the plug-in's analysis of the folder (`kd-index CATALOG dump NAME`, a tool Kindred's build makes), and `lands.json`: when each bead lands (`sorting.py ... times`)
- `taken/`: the kit folder and the WAV that Kindred exported in the `out` take, which the `taken` set holds
- `read/`: the narration as ElevenLabs made it, `lily.mp3`, and its transcript, `words.json`
- `voice.wav`, `voice.json`, `voice-places.json`, `voice-words.json`: the read cut into its lines, and when each word is
  said. Without them the edit estimates each line

Each Blender shot renders to numbered frames, which become the clip the film plays:

```bash
blender -b --factory-startup -P kindred/sorting.py -- $W/map.json $W/blender/final heap   # or sort, or drift
ffmpeg -framerate 30 -i $W/blender/final/heap/%04d.png -vf scale=out_color_matrix=bt709 -c:v h264_videotoolbox \
  -b:v 45M -g 15 -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709 public/kindred/heap.mp4
```

All of it runs at 96 BPM, so a bar is 2.5 s. A jump between two shots of one take is a whole number of bars.

```bash
W=~/.cache/hba-media/work/kindred
python3 kindred/voiceover.py text                               # read this in one pass, then transcribe it
uv run --isolated --python 3.12 kindred/voiceover.py split $W $W/read/lily.mp3 $W/read/words.json
python3 kindred/edit.py $W
uv run --isolated --python 3.12 --with-requirements music/requirements.txt kindred/mix.py $W
W=$W V=~/Movies/Kindred bash kindred/finish.sh
```

The read cost 3,130 ElevenLabs credits. Transcribing it was free from its own speech node, but that only lines up the text
it was given. Transcribing the audio file as an upload cost 1,100, and says what was really said. Both cut the lines in the
same places. Keep `read/`: changing the edit, mix or captions needs neither again.

The sets name each sound by the digest of its audio, so map the One Shots folder of Live's Core Library in Kindred
before opening them.

On macOS 27 the browser Remotion downloads can hang when it starts from inside `node_modules`. Copy it elsewhere and
name the copy in `BROWSER` for `finish.sh`.
