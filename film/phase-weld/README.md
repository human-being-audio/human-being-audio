# Phase Weld in Ableton Live · Stop turning things down

A 7:37 walkthrough at 30 fps, 48 kHz. Every demo is Phase Weld 1.2.1 playing in Live 12.2.7, picture and sound from the same take. The parts come from Kick Stencil, Subprint, Strike Body, HBA-2X9, Vitrelith and Cutline. The numbers on screen are measured from Live's recorded output. The sculpture's slabs follow the gain and parting the engine reports for the same settings, except in `duck` and `lock`, which are drawings.

## Recut

Restore `Source/public/pw` from `~/Movies/HBA - Phase Weld Walkthrough` to `film/public/pw`, with the fonts and `mark.svg` beside it, then run from `film/`:

```sh
npm ci
npx remotion studio src/weld.tsx --no-open
```

- [cut.py](cut.py) is the timeline: where each line and take starts, the levels and the captions. It writes `mix.wav`, `src/phase-weld.json` and the SRT. The kick takes are set by peak, because a loudness meter hardly hears a sub and the limiter must not touch a hit.
- [PhaseWeld.tsx](../src/PhaseWeld.tsx) is the picture. A shot names a clip, the second it starts from and the camera's left, top and width in the editor's 1280 x 800 points or Live's 1920 x 989.
- [lines.json](lines.json) is the script. New words need a new read, which [align.py](align.py) cuts into cues, and the two chapters where the narrator plays through Live need new takes.

`node phase-weld/sheet.mjs <dir> <second ...>` renders single frames for review. The final render uses Google Chrome, because Remotion's own headless browser stops on a Mac whose only display is Screen Sharing's virtual one.

```sh
npx remotion render src/weld.tsx PhaseWeld build/phase-weld/film.mp4 --scale=1.3333333333333333 --color-space=bt709 --crf=14 --image-format=jpeg --jpeg-quality=96 \
  --browser-executable="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --chrome-mode=chrome-for-testing
```

## Rebuild

Build Phase Weld's `dev` preset, and the engine hosts from `film/`. The parts at 120 BPM need a second `print-instrument`, built with `beat = 24000` in its source and saved as `build/phase-weld/print120`.

```sh
cmake -S learn/audio -B build/learn/audio/bin -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/learn/audio/bin --target weld-bench
uv run --isolated --no-project --python 3.12 --with openai-whisper==20250625 --with soundfile phase-weld/align.py
```

1. The last command above cuts the narrator's read into cues.
2. `weld_parts.py` prints the parts, `demos.py` writes the Live sets through [live_set.py](live_set.py). The template is any set Live has saved with Phase Weld on its first audio track. Build `preset2state` first with `build_preset2state.sh phase-weld` from the media skill.
3. Record with the [Ableton capture tools](../../.claude/skills/hba-product-media/references/live-control.md). Read `scale 2` in every take's log before moving on: when Screen Sharing drops, the display falls to 1080p without a word.
4. `clips.py` cuts the takes from bar 1 and paints out the sharing badges and private folder names.
5. `telemetry.py`, then `Blender -b -P phase-weld/sculpture.py -- <shot> <dir>` and `plates.sh <shot>`.
