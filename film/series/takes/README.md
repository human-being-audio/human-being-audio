# Editor performances

Each of the 23 released products has three 11.2-second cutaways and one 1920×1080 gallery detail. The clips are uncaptioned excerpts from the original Ableton Live 12 session recordings. The new scores have their own notes and automation. The editor performances show how the products move and are separate from the score.

Run from `film/` with Python 3.12, FFmpeg and ffprobe. A prepared media folder is enough to check the edit. To recut, use the production Mac with VideoToolbox, the full repository and the original capture cache.

```sh
python3 series/takes/takes.py --check
python3 series/takes/takes.py datum aperture
python3 series/takes/takes.py
python3 -m unittest discover -s series/takes
```

The last render command processes the whole collection. Output goes to `public/sessions/<slug>/{1.mp4,2.mp4,3.mp4,detail.webp}`. Running the command replaces those files. Use `--work` for a copy of `~/.cache/hba-media/work`.

In `cuts.json`, `xy` is the editor’s top left in the original 5120×2880 recording. `focus` is the detail rectangle in 2560×1600 editor pixels, as left, top, width, height. `detail` is the gallery filename. The three shots are in musical chapter order. `onset` is bar one in video seconds, measured with the HBA product media capture tools using the take’s configured first sound and audio/video offset. `bar` selects the first of eight bars at 172 BPM. Picture stretches to 42 frames per bar. The script checks the recording hash before processing and exports silent 30 fps H.264 in Rec. 709. Check the editor bounds, control labels and movement before accepting a new recording.
