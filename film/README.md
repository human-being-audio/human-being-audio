# Signal Matter

A 72.8-second Human Being Audio film. Seven instruments and effects make one drum & bass track. The editor cutaways are earlier Live 12 performances on matching factory sounds. The new music comes from the same products’ engines, with its own notes, automation and mix. The scrolling waveforms come from this score. The metal sculpture moves to the beat.

The [Product Sessions](series/README.md) branch of this project includes separate 56-second films for individual products.

A product’s website gallery, card and press picture come from its editor, off screen, with [gallery.py](gallery.py).

The [Phase Weld walkthrough](phase-weld/README.md) shows the plug-in at work in Live 12. The [Backplane](backplane/README.md) and [Breakbone](breakbone/README.md) walkthroughs were made with the same tools.

The [Prism Vein walkthrough](prism-vein/README.md) shows how to play chords over a drum break with a second MIDI track in Live 12.

The [Field Guides](learn/README.md) pair four shorter lessons with playable examples and downloadable backing tracks.

The [Peak Mantle walkthrough](peak-mantle/README.md) is an eight-minute film recorded in Live 12, in 4K.

The [Kindred walkthrough](kindred/README.md) is an eight-minute film recorded in Live 12.

## Start with the saved edit

Git holds the production source. The approved recordings, renders and music live in the local delivery archive at `~/Movies/HBA - Catalogue 2026-12-14/Signal Matter`. Keep its `Source/` folder with the masters. It includes the catalog, studio mark and editor font, so you can preview or deliver the approved cut from a duplicate of that folder.

For a fresh checkout on the production Mac, restore the media from `film/` before opening Studio. `restore.py` gives files saved under a product’s former name its present one, `--stills-only` adds the products released since, and `finish.py` measures the restored stems again.

```sh
npm ci
python3 restore.py "$HOME/Movies/HBA - Catalogue 2026-12-14/Signal Matter/Source/film/public" public
python3 footage/footage.py --stills-only
python3 footage/footage.py --check
uv run --isolated --python 3.12 --with-requirements music/requirements.txt finish.py
```

On another machine, transfer the archive first. Rebuilding the original edit without that archive requires the raw Live takes and the selected voice recordings.

Run from `film/` with Node 26, npm, uv and FFmpeg with ffprobe on PATH. The lockfiles pin the project dependencies. Remotion downloads its browser on first render.

```sh
npm run dev
# Select SignalMatter in the Studio URL printed in the terminal.
# In another terminal, from the same directory
npm test
npm run lint
npm run deliver -- "$HOME/Movies/HBA - New Cut"
npm run review -- "$HOME/Movies/HBA - New Cut"
```

Use a new output directory per revision. Delivery renders a 2560×1440 picture from a 1920×1080 design grid with native 1440p Blender video, Retina editors and scalable type. It encodes the picture once and muxes both 48 kHz mixes. Both AAC encodes use a 1.3 dB trim for reconstructed peaks. The WAVs retain their original level. It writes the cover, the voiced version’s SRT, upload copy, WAVs, stems and a JSON record of format, full decode and post-AAC loudness. To repeat just the checks run `npm run deliver -- "$HOME/Movies/HBA - New Cut" --check-only`. No network synthesis is part of delivery.

## Change the cut

- **Copy and offer.** Edit `edit.json` for the opening, URL, optional short offer, cover line, formats and feature text. Keep the offer empty to omit it. Update `YouTube.txt` with the new credits and timestamps.
- **Shots.** Each of the seven features occupies 168 frames. Set `detailFirst`, the local `cut` frame and the `focus` rectangle in source pixels, ordered left, top, width, height. For an effect, `dry` sets the comparison point and `states` names the two listens. Match that point in the music and footage. Use Studio’s Detail composition with index 0 through 6 to isolate an editor. The main timeline is in `src/Composition.tsx`, the graphic treatment in `src/Feature.tsx`, `src/HeadTail.tsx` and `src/Design.tsx`. The design uses the studio SVG and the website’s Anybody and Martian Mono.
- **Products.** Choose slugs with no stage in `../studio.json`. Supply the matching silent 168-frame 2560×1600 clip in `public/ui/` and stereo stem in `public/sound/stems/`. Change the score and the cut recipe together. Refresh the gallery for every released product with `python3 footage/footage.py --stills-only`. Recheck the six-column suite shot when the catalog changes. Adding more than seven solos also needs new timeline, score and waveform offsets.
- **Audio and captions.** For the exact cut use the three supplied ElevenLabs Lily v4 recordings. The voice cues in `edit.json` use absolute video frames, with optional `duck` in dB. Change a cue’s text only with a new recording. To deliberately synthesize a replacement, move the corresponding MP3 out of `public/vo/` first. Run e.g. `zsh -lic 'python3 voice.py 1'` in the configured shell. This explicit step uses API credits. Synthesis can vary, so keep each selected take. For a new timing or mix, run `uv run --isolated --python 3.12 --with-requirements music/requirements.txt finish.py` before previewing. Delivery does this automatically. The mono voice is centered in stereo. The ducked bed and voice sum to mix.wav within 24-bit rounding. The instrumental uses the unducked music.
- **Review.** Check the title and lower edges in the new rendered frames. Listen at 33.6 and 36.4 seconds for the dry and reverberant stabs, at 39.2, 40.6 and 43.4 for the clean, sliced and warped drums and at 50.4 for the drop. The URL resolves after the tunnel at 67.2 seconds. The three caption cues are speech only. The review command uses the voiced master to make a 720p screening copy with chapter stops at the listening comparisons and a 24-frame contact sheet.

## Rebuild individual sources

Read [music](music/README.md) for the C++ engine host, patches, arrangement and stem import in Live, [footage](footage/README.md) for the raw session recordings and [Blender](blender/README.md) for the cameras and geometry. The archived clips, Blender plates and voice takes suffice for routine edits. Recutting the original sessions specifically requires the local HBA media cache. Regenerating the score or refreshing the galleries requires the parent repository. GPU rendering can differ by a colour level. No code installs a plug-in or drives a DAW.
