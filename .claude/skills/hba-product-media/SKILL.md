---
name: hba-product-media
description: Make or revise Human Being Audio plug-in demos and Product Sessions, including Blender shots, real editor performances, ElevenLabs narration, mixes, captions and product-page media. Also covers gallery captures and factory showcase clips.
---

# HBA product treatment

The product page shows the demo video, its titled poster and an eight-shot gallery.
The homepage card shows the editor on its own. The heading below it supplies the title.

## Direction for new films

Use [Livecut Redux 3.0](../../../film/livecut/README.md) as the approved reference for pace, sound and voice.
Choose the length, tempo and examples to suit the plug-in. The timings below describe the approved cut.

- **Start by ear.** Pick one musical problem and a source that exposes it. Play a short hook, fade the
  accompaniment quickly, then give the listener the source alone and the same phrase processed at a comparable
  level. Keep the featured sound steady through narration. Leave complete fills, transitions and decay tails
  free of speech. Bring the arrangement back once for the payoff if it helps. Avoid a backing track that
  ducks on every line or keeps dropping in and out.
- **Talk like a musician.** Use ElevenLabs **Lily** with **Eleven v4** for new narrated product films.
  Aim for a natural, neutral female delivery with warmth and a little curiosity. Cue an audible change in
  everyday language, then let it happen. “Listen to the snare as I slide across these two pads.” Let the
  picture carry most control names and values. Cut a line if the listener learns more by hearing the next bar.
- **Record one continuous read.** Use the [voice recipe](../../../film/livecut/voiceover.py) with one paragraph
  per cue, the warm conversational direction and character timestamps. Adapt the script and output paths in
  the new production. Split in the pauses, check breaths and consonants by ear and place each cue against the
  performance. Save the chosen recording and alignment. Reuse them for timing edits without spending credits.
- **Give the product its own visual idea.** Build original Blender geometry whose motion explains the sound.
  Livecut splits a measured waveform into moving blocks above eight pads. Find a different physical action for
  the next plug-in. Retire the recurring blooming form. Cut on musical events into large, readable views of the
  actual editor. Capture the gesture and its audio together where possible. Identify illustrative shots honestly.
- **Give the examples time.** Livecut runs 89 seconds, with seven short cues. Its backing fades by 2.8 seconds
  and returns at 72.6. Use the time a listener needs to compare the sounds. Keep the first few seconds engaging
  and the brand and URL ending short.

## Choose the production path

- For a new narrated performance, follow the [Livecut production guide](../../../film/livecut/README.md) and
  [shot timeline](../../../film/src/Livecut.tsx). Reuse the timing, mix and delivery approach in the new
  product's own files. The offscreen harness gives genuine editor and processor takes. Show Ableton Live
  when the host interaction itself matters and a safe session is available.
- For an existing cut, restore its own sources. The [Product Sessions guide](../../../film/series/README.md)
  covers earlier catalogue edits. For an audio-only revision, preserve approved visuals and remux the new
  audio into each existing encode with FFmpeg `-c:v copy`. Check the video stream hashes and timestamps.
- For gallery stills of the editor alone, which need no Live session, list the product's eight shots in
  [film/gallery.py](../../../film/gallery.py) and run it. Retake them when the editor they show changes.
- For fresh Live footage or stills of a session, use the capture pipeline below. Skip capture, installation and
  gallery replacement when the approved assets already cover the brief. For standalone showcase clips,
  use the separate section at the end.

## Delivery and listening checks

- `web/public/media/<slug>/<slug>-demo.mp4` + `.webm` (1920x1080, 30 fps, -15.5 LUFS) and
  `<slug>-demo.vtt` for English captions, `<slug>-demo-poster.webp` for the player, `<slug>-card.webp` for the catalogue, plus `gallery/01..08-*.webp` (1:1 details 1920x1080 marked `detail: true`).
- Keep a voiced master, clean instrumental, separate stems, matching SRT and editable source media in the
  delivery folder for a narrated film. Keep heavy renders out of Git. A website merge and a YouTube upload
  each need their own authorization.
- Listen to the encoded film, including the transitions. Compare the instrument under speech with the same
  stem alone and check for pumping, masked details and surprise backing entrances. For the Livecut archive,
  run `uv run --locked python -m unittest livecut.test_mix` from `film/` with the printed stems restored.
  Adapt the [mix checks](../../../film/livecut/test_mix.py) to the listening windows of each new film.
- For site changes follow [site wiring and release](references/site-and-release.md) and run `cd web && npm test`.
- Captions, labels and alt text that are true of what is on screen and of the product (a reviewer checks them).
- Review the whole change before the PR. Wait for the user to authorize merging.

## Choose a source

- Show what the product is best at. Effects and filters: long held notes with the modulation moving
  (the Pole Field video dropped its harsh "Neuro Chew" preset for this). Synths that generate their own motion:
  use the internal generator, not MIDI notes that fight it (Torus Glide uses Drone Hold, see products.md).
- The instrument must be audible. No breakbeats or extra voices under a tonal effect; keep the source up front
  (Prism Vein: Color ~0.5, its mix of the colour). No drones the captions don't explain (Kick Stencil's Ref Sub).
- Every caption claim must be checkable in the source or on screen ("12-voice", not "16-voice").
- Keep replies short and progress visible; the founder judges by what they can see and play.

## Ableton capture pipeline

Run the commands below from the skill directory (`cd .claude/skills/hba-product-media`); the scripts find the
repo themselves. The worked configs in `examples/kick-stencil` (instrument) and `examples/prism-vein`
(effect on stems) are the real ones behind the shipped videos. Keep work files under
`~/.cache/hba-media/work/<slug>/` (takes/, stills/, edit/), not the session scratchpad: a reboot wipes /tmp.

### 0. Setup and the plug-in under test

```bash
scripts/setup.sh          # compiles rec/snap, makes ~/.cache/hba-media/venv
```
Run Python scripts with `~/.cache/hba-media/venv/bin/python` (numpy, Pillow). Captions need the site's
fonts and Playwright's Chromium: `cd web && npm ci && npx playwright install chromium`.

Build, test and validate the product, and install only if all pass: `cmake --preset dev` / `cmake --build
--preset dev` / `ctest --preset dev` in `products/<slug>`, then
`/Applications/pluginval.app/Contents/MacOS/pluginval --strictness-level 10 --validate <built .vst3>`. To install,
reconfigure with `-D<NS>_INSTALL_PLUGIN=ON` (`DT_INSTALL_PLUGIN`, `PV_INSTALL_PLUGIN`, `LC_INSTALL_PLUGIN`,
...) and rebuild, or copy the built `.vst3` into `~/Library/Audio/Plug-Ins/VST3`.
Live loads a root-owned
copy in `/Library/Audio/Plug-Ins/VST3` over the user folder — check both versions; if a stale system copy
exists, ask the user to `sudo mv` it aside (never run sudo yourself).

### 1. Plan the takes

Audition the presets and plan the comparison before recording. The older Kick Stencil and Prism Vein
`video.json` edits use three 16-bar takes at 172 BPM for a 26-bar cut. Use their wide session views,
close-ups and 1:1 details as framing examples. Choose the tempo and number of takes for the music.

### 2. Sets

```bash
scripts/build_preset2state.sh <slug>          # once per product; prints preset -> plug-in state rows
scripts/build_stems.sh ~/.cache/hba-media/stems   # effects only: dry reese/fifths/chords/break stems
python3 scripts/make_live_set.py <set.json> "<work>/<Product> Demo Project"
```
Write one `set-<take>.json` per take (see examples). Key ideas, explained in `references/live-sets.md`:
- `preset` loads a factory preset into the device state; `state` overrides plug-in values; `params` lists the
  parameters the set automates (normalised 0..1); `automation` is `[beat, value]` breakpoints; `lanes` unfolds them.
- If the plug-in makes sound while the transport is stopped (sequencers, drones, holds), gate it: automate its
  run/hold parameter 0 at beat 0 → 1 at beat 0.02, so bar 1 is the first sound and the edit finds it.
- A product without a QA set needs a `profiles.json` entry (`vst3`, `root`, `laneOffset`, `nameAttr`, plus
  `cloneFrom` and its class ID from `Contents/Resources/moduleinfo.json`) and a `scripts/preset2state/<slug>.cpp`;
  see `references/live-sets.md`.

### 3. Capture each take (background control; details in `references/live-control.md`)

The wrench click makes Live the active app, and the plug-in window hides for good (until a relaunch) the moment
another app takes focus. Before the first take, tell the user that each take needs about 45 s with Live in front
and no clicks or typing in other apps. Ask them to quit Screen Sharing, or run the takes while they're away, and
tell subagents not to run pluginval or anything else that opens a window while takes run.

Close Live's browser once before the takes (View ▸ Browser) so the wide shots can use the whole frame. Per take,
following live-control.md's "Per-take routine": quit Live (Don't Save), `open -g <set.als>`, View ▸ Zoom to Time
Selection (not Device View: the sets open with it shown), then one `app_batch` on the main window that clicks
Re-Enable Automation and the device wrench by coordinate. `open -a "Ableton Live 12 Suite"`, confirm with `snap`
(2560 wide) and `lsappinfo front` that the plug-in window is up and Live is in front, and click the editor page if
the take needs one. Then:
```bash
scripts/capture/take.sh <work> <take> 27 "<Product>/"   # records 27 s + stills in the background
```
and immediately `app_click` Play on Live's main window (a fresh load sits at 1.1.1; no Stop). Wait for
`REC_CLOSED` in the log and `stills/<take>/DONE` with an until-loop, then:
```bash
~/.cache/hba-media/venv/bin/python scripts/check_takes.py <work> "<Product>/" [--grid]
```
It reports bar 1, usable bars, the window rect and the quietest 50 ms — a high floor between hits means a drone.
It also flags plug-in stills that fell back to the composite, which means the window hid mid-take; redo that take.
Never `app_screenshot` the plug-in window mid-take: it hides plug-in windows until Live is relaunched.

### 4. Cut, master, encode an existing Live template

```bash
node scripts/captions.mjs <captions.json> <work>/edit/caps
~/.cache/hba-media/venv/bin/python scripts/build_video.py <video.json>
scripts/finish_video.sh <work> <slug>
```
Look at a contact sheet of the master (`ffmpeg ... select=eq(n\,N)+...,tile=3x3`) before encoding is final: check
every shot's framing, caption wrap, and that the detail crops show whole controls. Where no offset clears a word,
`cover` (in `video.json`'s take or a gallery item: `[x, y, w, h, colour]` boxes in content px) paints the fragment out.

### 5. Gallery and catalogue card

```bash
~/.cache/hba-media/venv/bin/python scripts/make_gallery.py <gallery.json>
```
The `poster` take in gallery.json supplies the clean editor card. The film encoder supplies the titled video poster.
The gallery script writes the WebPs and the card straight into `web/public/media/<slug>/`, a contact sheet, and the gallery entries
for media.ts. Aim for: two session shots (01 and 08), three full views, three 1:1 details.

### 6. Site, review, PR

Copy `<work>/edit/out/<slug>-demo.{mp4,webm}` into `web/public/media/<slug>/`, add the media.ts entry, run `cd web && npm test`. Then one review of the whole change by a subagent given the PNG
originals, the contact sheet, the automation per take and the product source — it has caught a wrong alt text,
a drone under a video, a chord label without its 9th and a false voice count. Fix what it confirms, then follow
`references/site-and-release.md` for branches, stacked PRs, merging and the Vercel deploy check.

## Website audio clips (factory/showcase)

Different from the video: six short rendered clips per product. Read `references/showcase-clips.md` before
changing them; the short version is real sources through the engine, no demo exciter, no drums under tonal
effects, notes inside the harmony the effect is given, and `build_showcase.py --product <slug>` (or
`--measure <slug>` for a product without a recipe). No CI job has `ffmpeg`, so run
`python3 factory/showcase/build_showcase.py --check <slug>` before committing.

## Reference files

- `references/live-control.md` — driving Live in the background, capture tools, and every failure seen so far
  (including the solved post-reboot display/window issue).
- `references/live-sets.md` — the set spec, what make_live_set.py does, lane offsets, state quirks.
- `references/products.md` — per-product notes: presets that worked, views, gating, quirks, window sizes.
- `references/site-and-release.md` — media.ts, tests, budgets, PR stacking, merging, deploy check.
- `references/showcase-clips.md` — re-making factory/showcase web clips.
