# Editor footage

The seven silent plates in `public/ui/` come from the studio’s original Ableton Live 12 product sessions. Each released product has one WebP, the first full Retina editor after the opening shot of its web gallery. The silent recordings retain their original headers. `src/Wordmark.tsx` sets the editor name from the current catalog while the performance plays. The recordings and stills live in the local production archive. The film can be cut and rendered from those assets without running Live, touching a session or opening the raw screen recordings.

From `film/`, with Python 3, FFmpeg with libx264, and ffprobe installed, use these commands.

```sh
python3 -m unittest discover -s footage
python3 footage/footage.py --check
python3 footage/footage.py --stills-only
python3 footage/footage.py --work ~/.cache/hba-media/work
```

The first two commands check the recipe and prepared media. The third refreshes the galleries. The last rebuilds both stills and video from the original local treatment captures, which are needed only for a recut. The repo’s web videos already contain captions and detail crops, so they cannot replace the camera originals.

## Shot changes

Choose a released slug in `edit.json`, add its take in `footage/cuts.json`, and remove the retired shot’s row. The capture SHA-256 pins the exact 5120 × 2880 recording. The 2560 × 1600 editor begins at (2480, 1118) in these eight takes. If a window moves, change the crop in `filters()` before cutting that take. Keep OS chrome, desktop contents and the capture badge outside the frame. Check full-frame corners and the first and last shot frames after every change.

`onset` is the first musical downbeat on the recording’s video clock, in seconds. It comes from the product-media skill’s `media_common.take()` as `onset - d`. `bar` counts from 1 in that session. The cut conforms 172 BPM to 42 frames per bar at 30 fps. `dry` in the film edit counts frames of actual idle pre-roll before the effect activates. `editorLagFrames` advances a visibly delayed interface after frame-rate conversion. `lastBar` cuts to another performance for the fourth bar.

| Editor | Take | Selected motion |
| --- | --- | --- |
| Kick Stencil | Neuro Core 52 | Click and Boom change while the hits play |
| Strike Body | Neuro Crack 185Hz | Punch rises through the backbeat and fill |
| Tract Form | Throat Formant | Morph X crosses the vocal field |
| Subprint | Bristol Chest Roller | Open and Detune move on a seven-voice Reese |
| HBA-2X9 | Saw Stack Cathedral | Chords light the filter path |
| Lumenverb | Breathing Vault | The chamber starts moving at frame 84 |
| Livecut Redux | Break 172 Chopper, WarpCut Drill | Slicing starts at frame 42 and switches from CutProc11 to WarpCut at frame 126 |

The soundtrack is a new arrangement with separate engine renders. The displays show the same factory sounds in existing performances, aligned to the film’s beat. The source notes, stems, automation and individual displayed values can differ from the new score.
