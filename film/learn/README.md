# Field Guides

[Blind Corner · chapters 05–08](track/README.md) follows one drum and bass track from a blank Live Set to the master.

## Reprinting the original audio

The published listening studies and Blind Corner use the earlier Tract Form engine, including its Warm Analog Sub and Throat Formant Post presets. To reproduce those recordings, or to prepare the Tract Form lesson with the editor picture it shows, run the recipes from the complete studio checkout at `de890abb7`, including that revision’s preset converter. Build the converter in a separate `HBA_MEDIA_HOME` to keep the current one available. Build the [editable Live Set](track/live/README.md) from the current checkout using that score. The Tract Form product film has its own score and editor recordings in [Product Sessions](../series/README.md).

## Foundations · chapters 01–04

Each guide connects one change you can hear, a small exercise in a track and one line from the plug-in’s engine. The website serves the finished films, English captions, posters, a MIDI part and seven synchronised audio files per chapter directly from `web/public/learn`. Viewing the guides and rebuilding the website need no film tools or speech account.

## Preview and edit

- Run `npm ci` and `npm run dev` from `web/` and open `/learn`. The lesson text, screen index, quoted line, and listening prompts live in [lessons.ts](../../web/lib/lessons.ts). The guide pages, player and Pole Field experiments live in [app/learn](../../web/app/learn). Set a product’s `learnHref` in [catalog.ts](../../web/lib/catalog.ts) to link its page and manual. The lesson list supplies the static routes and sitemap.
- [edits.json](edits.json) holds the picture edit. Each card has a title, a listening cue and an optional spoken line. The gallery image shows the starting preset. Use `focus` to centre the push into the image. Keep the shot order in [Study.tsx](../src/Study.tsx) and [teach.py](teach.py) together. Each shot is 168 frames, 268,800 samples or four bars. Seven shots at 30 fps make 39.2 seconds. The first shot previews C, followed by A, B, C, the starting preset over B, a second listen to C and an exercise over C.
- The A, B and C takes come from the C++ engines. The website plays them and the backing from a common start time. It changes gain over 16 ms, with a fixed 0.74 trim in both solo and mix. The film has its own narration mix. The optional Pole Field experiments use simplified browser models.

## Studio challenges

Each chapter links directly to its intermediate exercise at `/learn/<slug>#practice`. Edit the brief, explanations, manual anchor and implementation references in [practice.ts](../../web/lib/practice.ts). The three settings, explanations and diagram rows follow the order of the x, y and z recordings. The target is the zero-based index of the take that meets the brief. The listener can reshuffle the takes after the reveal.

[Audio regeneration](audio/README.md) rebuilds the MIDI, the listening files and the data for [the comparison diagrams](../../web/app/learn/take-diagram.tsx). The web tests read the implementation and the test source at the linked lines. Keep the short identifying fragments current if those lines move.

## Restore a saved edit

Keep the local archive at `~/Movies/HBA - Field Guides`. Its Source folder includes the selected voice takes, music, measured Blender plates, fonts and prepared Remotion assets. From a clean checkout, run these commands from `film/`. Use Node 26, npm, uv, FFmpeg with ffprobe, and cwebp. Remotion may download a browser on first use.

```sh
npm ci
uv venv --python 3.12
uv pip install -r music/requirements.txt
saved="$HOME/Movies/HBA - Field Guides/Source/film"
python3 restore.py "$saved/public" public
python3 restore.py "$saved/build/learn/audio" build/learn/audio
for slug in pole-field tract-form cutline lumenverb; do
  mkdir -p "build/learn/blender/$slug"
  cp "public/learn/$slug/"*.mp4 "build/learn/blender/$slug/"
done
cp "$HOME/Movies/HBA - Catalogue 2026-12-14/Learn/Voice/Lumenverb.mp3" public/learn/lumenverb/4.mp3
.venv/bin/python learn/teach.py prepare lumenverb
npx remotion studio src/Study.tsx --no-open
```

The original archive predates Lumenverb. The last two steps before Studio restore the revised take and rebuild lesson 04 with the current editor and captions. For a new mix, captions or editor view, run `prepare`. Run `deliver` for the finished master and site media. Both accept more than one slug. They replace that lesson’s generated files. Neither calls ElevenLabs.

```sh
.venv/bin/python learn/teach.py prepare cutline
.venv/bin/python learn/teach.py deliver cutline
```

Each high-quality H.264 master is in `build/learn/masters/<slug>/film.mp4`. The web version uses the same 48 kHz stereo AAC stream and a smaller picture. Delivery checks the file size and decodes the web film. Inspect the preset close-up at 22.4 seconds and switch the English captions on in the browser.

## Change the recordings

1. Follow the [audio instructions](audio/README.md) to rebuild the engine hosts and write the four-bar examples and accompaniments. For timing or pitch changes, review the measured bands and the animated grid in the [Blender instructions](blender/README.md). Rebuild the corresponding plates before preparing the edit.
2. Keep the chosen Lily v4 voice takes under `public/learn/<slug>/{0,2,4,6}.mp3`. For a new performance, use mono speech files matching the card text. To commission four new ElevenLabs takes, move the existing set aside, then run e.g. `zsh -lic '.venv/bin/python learn/teach.py record cutline'` in the configured shell. This explicit recording step spends credits. Delivery uses the saved takes so a recut keeps the same performance.
3. Run the preparation and delivery commands above. Recheck the sound and visual timing together. The 24-bit music and the backing files remain separate from the narration.

## Checks

From `film/` run the following after restoring or generating the recordings.

```sh
npm run lint
npm test
.venv/bin/python -m unittest discover -s learn
.venv/bin/python -m unittest discover -s learn/audio
.venv/bin/python -m unittest discover -s learn/blender
```

From `web/` run `npm test`, `npm run typecheck`, `npm run lint`, `npm run build`, then `npm run test:e2e`. These check the source lines, product links, media, lab controls, mobile layout and the handoff between loop and film.
