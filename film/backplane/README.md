# Backplane in Ableton Live · Change one part of a sound

A 7:11 walkthrough at 30 fps, 48 kHz. Every demo is Backplane 1.2.2 playing in Live 12.2.7, picture and sound from the same take. The parts come from Cutline, Strike Body, Subprint and HBA-2X9 at 171.43 BPM, so a bar is 1.4 s and 42 frames. The numbers on screen are measured from Live's recorded output, except "Within 0.2 dB", which is the engine's own output against its input. The streams on the board are as thick as the loop is loud in each lane of Backplane's split. The board and the blocks that plug into it are drawings.

The phone parts play through a 300 Hz to 8 kHz filter, turned up 22 dB both before and after the curve is bent.

## Recut

Restore `Source/public/bp` from `~/Movies/HBA - Backplane Walkthrough` to `film/public/bp`, with the fonts and `mark.svg` beside it, then run from `film/`:

```sh
npm ci
npx remotion studio src/rack.tsx --no-open
```

- [timeline.py](timeline.py) says where each chapter, line and take starts, and how loud it is. It writes `mix.wav`, `src/backplane.json` and the captions. `HALVES` names the words where a line is cut in two, so that what it says lands on what happens.
- [Backplane.tsx](../src/Backplane.tsx) is the picture, on the camera, pointer and captions it shares with Phase Weld in [liveFilm.tsx](../src/liveFilm.tsx).
- [lines.json](lines.json) is the script. New words need a new read, which `phase-weld/align.py backplane` cuts into cues.

`ENTRY=src/rack.tsx FILM=Backplane node phase-weld/sheet.mjs <dir> <second ...>` renders single frames for review. The final render:

```sh
npx remotion render src/rack.tsx Backplane build/backplane/film.mp4 --scale=1.3333333333333333 --color-space=bt709 --crf=14 --image-format=jpeg --jpeg-quality=96 \
  --browser-executable="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --chrome-mode=chrome-for-testing
```

## Rebuild

Build Backplane's `dev` preset, `preset2state` with `build_preset2state.sh backplane` from the media skill, and the engine host from `film/`:

```sh
cmake -S learn/audio -B build/learn/audio/bin -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/learn/audio/bin --target rack-bench
```

1. `racks.py` prints the parts. `rack_sets.py` writes the Live sets, through Phase Weld's [live_set.py](../phase-weld/live_set.py).
2. Record with the [Ableton capture tools](../../.claude/skills/hba-product-media/references/live-control.md). Backplane's window hides whenever Live loses focus, so bring Live to the front between the wrench click and the recording. In `start`, the split tabs and the effect menu need a raw press.
3. `rolls.py` cuts the takes from bar 1 and paints out the sharing badges and private folder names. `measure.py` reads the numbers.
4. `streams.py`, then `Blender -b -P backplane/board.py -- <shot> <dir>` and `FILM=backplane OUT=bp phase-weld/plates.sh <shot>`.
