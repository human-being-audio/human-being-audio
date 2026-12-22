# Product Sessions

These 23 screening cuts each tell one product’s story in 40 bars. The screening archive keeps the previous website videos for comparison with the approved Product Sessions.

Open `~/Movies/HBA - Catalogue 2026-12-14/Sessions/index.html` in Chrome or Safari. **A** selects the master and **B** selects the archived website film. A fresh review uses the labels Draft and Current. **N** starts a private timestamped note. Export notes before switching browsers. See the [screening guide](screening/README.md) for playlist controls and the offline browser test.

## Open an edit

The repository holds code, copy and cut decisions. The separate production archive contains the exact voice recordings, soundtracks, editor performances and Blender projects. Its `Source/` directory includes the catalog, brand mark and a copy of the edit. Duplicate that directory for routine work or restore the media to a fresh checkout as follows. Run these commands at the repository root, then work from `film/`.

```sh
archive="$HOME/Movies/HBA - Catalogue 2026-12-14"
(cd "$archive/Source" && shasum -a 256 --check SHA256SUMS)
cd film
python3 restore.py "$archive/Source/film/public" public
npm ci
uv venv --python 3.12 .venv
uv pip install --python .venv/bin/python -r music/requirements.txt
npm run dev
```

Pick `Session-kick-stencil` or any other `Session-<slug>` composition. Use the Node versions in `package.json`, FFmpeg with libx264, and ffprobe. Changing the score or preparing new Live footage requires the full product repository. Playback and rendering from the saved assets need neither a DAW nor an API call.

## Direct a film

- [direction.json](direction.json) determines screening order, product colour, short role, sculpture, spoken prompt and any final AAC trim in decibels. Use product names from `studio.json`. The new performances are variations on factory patches. The Live 12 recordings are separate demonstrations, so knob movements and meters can differ from the score. The waveform comes from the actual music.
- [Instrument scores](instruments/README.md) and [effect scores](effects/README.md) generate the 48 kHz stereo music directly from the product engines. Their respective `chapters.json` files hold the titles, listening cues and source references. For instruments the first three source names also select the patches. Edit the voice, text, music and [Live take order](takes/README.md) together.
- The editor wordmark is drawn from the same catalogue name as the title. Keep `Inter-Medium.ttf` and `Inter-Regular.ttf` in `modules/visage-ui/fonts/` alongside the film sources when moving the project. The wide shots use the product’s own icon, then the name at x=116 and baseline y=67 in the 2560 × 1600 capture. Check that the crop still matches when replacing a take. Kick Stencil also labels the note readout. The third HBA-2X9 take names the instrument inside the Matrix description. The final close-ups use the matching gallery artwork, so refresh `public/sessions/<slug>/detail.webp` from `web/public/media/<slug>/gallery/` whenever the still in `takes/cuts.json` changes.
- [Sessions.tsx](../src/Sessions.tsx) cuts between the full editor and the region in `takes/cuts.json`. The opener uses four bars. The three solos begin at 5.6, 16.8 and 28 seconds. Each effect plays four bars dry and four processed, with the switch at 11.2, 22.4 or 33.6 seconds. The arrangement returns at 39.2 seconds and the brand card at 50.4 seconds. One bar is 42 frames at 30 fps or 67,200 samples.
- [motion.py](motion.py) defines six new camera paths, ring positions and beat responses. [forms.py](forms.py) uses the mesh, studio and materials in `public/metal/hook.blend` from [Signal Matter](../blender/README.md). Run `./series/forms.sh pulse` on the production Mac to replace one 168-frame plate and scene, or omit the argument for all six. The renderer uses Blender 5.2.2 LTS on Metal. Keep hand-edited scenes separately. The return and tunnel use the original flagship plates.
- The opening speech uses Lily and Eleven v4. The closing line is the approved Signal Matter recording. After changing a line, move that product’s `prompt.mp3` aside and explicitly run `zsh -lic '.venv/bin/python series/sessions.py record kick-stencil'` from `film/` with the shell key available. This uses credits. Keep the selected take because new readings can vary.

### Sendust

The catalogue archive includes the dub cut in `film/public/sessions/sendust/`. Use the new intro, mix, waveform and three editor takes together. Render with `.venv/bin/python series/deliver_sessions.py "$dest" sendust`.

The 56-second edit runs at half the usual tempo. Each comparison plays two bars dry and two through the tape. The full mix uses the exact solo performances, including the snare send on beat three. The final close-up follows that send. See [the score](effects/README.md) for automation and [the takes](takes/README.md) for capture.

### Tract Form

The Tract Form replacement uses the native editor at 30 fps. Its three performances use the score’s MIDI and automation at 48 kHz, with 1,600 samples per frame. The native takes go straight through the format and hash checks in `takes.py`. Each shot can override the shared focus rectangle to frame the ribbon, pattern or operator pairs.

The catalogue archive includes the 4.1.1 episode. To reprint the takes on the capture Mac, see `~/Movies/HBA - Tract Form - 4.1.1/Source/Capture`.

## Render review copies

Choose a new destination for a new pass. These commands replace files with matching names. The first step writes the mix, measured waveform, captions and 1080p MP4, decodes the AAC and video, and checks stream timing, levels and fast start. For a new screening, seed `Current/` once from the original delivery archive. Omit `--originals` on subsequent refreshes to preserve the comparison set. The chaptered reel uses the finished pictures and the corresponding PCM mixes. Its continuous AAC encode has an additional 0.7 dB of headroom for peaks that differ from the individual encodes.

```sh
archive="$HOME/Movies/HBA - Catalogue 2026-12-14/Sessions"
dest="$HOME/Movies/HBA - Product Sessions - Next"
.venv/bin/python series/deliver_sessions.py "$dest" all
.venv/bin/python series/screening/screening.py "$dest" --originals "$archive/Current"
.venv/bin/python series/reel.py "$dest"
```

For one film replace `all` with e.g. `lumenverb` and use `--preview` on the screening command while other films are pending. To refresh only the Studio audio and waveform, use `.venv/bin/python series/sessions.py mix lumenverb`. Use delivery’s `--mux-only` only if the cached picture and prepared mix already match the edit. A change to music requires a fresh picture. Check the contact sheets and measurements in `Checks/`. Use the draft render script for internal review only.

## Encode for product pages

From `film/` on the matching edit, restore the archive and verify its checksums first. With FFmpeg (libx264, libvpx-vp9 and libopus) and cwebp installed, run

```sh
.venv/bin/python series/web_encode.py "$archive" all
```

Use a slug in place of `all` for one product. The encoder verifies the screening MP4 against `Checks/` and replaces the matching poster, MP4 and WebM in `web/public/media/<slug>/`. MP4 keeps the original AAC stream. WebM uses the matching `public/sessions/<slug>/mix.wav` and final trim. Keep those mixes and the approved masters together. Use `--formats webp` to update just the poster. The default uses two passes for both video codecs. For faster batches, `--realtime-vp9` uses one pass for WebM at the same target bitrate. This gives less precise size control. Leave the option off for Backplane and Kymogram, whose single-pass exports exceed the 12 MiB site limit.

Update the English `<slug>-demo.vtt` file alongside the videos when a line or listening cue changes. The product page description, artwork text and duration live in `web/lib/media.ts`. Run `npm test`, `npm run build` and `npx playwright test tests/browser/product-media.spec.ts` from `web/` and check playback on desktop and mobile.

## Checks

```sh
npm run lint
npm test
for suite in series series/effects series/takes series/screening; do
  .venv/bin/python -m unittest discover -s "$suite" || exit 1
done
.venv/bin/python series/instruments/test_scores.py
.venv/bin/python series/takes/takes.py --check
```
