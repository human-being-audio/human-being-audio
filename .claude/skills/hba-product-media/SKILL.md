---
name: hba-product-media
description: Make a Human Being Audio "product treatment" — a 30–60 s demo video and an eight-shot Retina screenshot gallery of one studio plug-in, captured live in Ableton Live 12 under background control (generated .als sets, ScreenCaptureKit recording; Live needs focus only during each take), cut with captions, mastered, encoded, and wired into the homepage card via web/lib/media.ts with passing web tests, then PR'd. Also covers re-making a product's website audio demo clips (factory/showcase). Use this whenever the user asks for a product treatment, demo video, product video, screenshots, gallery, poster, media or showcase clips for any HBA plug-in (Tract Form, Pole Field, Cutline, Torus Glide, Strike Body, Livecut Redux, Lineage, Datum, Prism Vein, Ligature, Valence, Continuum, Bench, Conduit, Diptych, Aperture, Remanence, Crestline, Recoil, Tessera, Halide, Coriolis or a new one), or to re-capture, re-cut or fix one, even if they don't say "treatment".
---

# HBA product treatment

A treatment is what a product's homepage card shows: a demo video recorded live in Ableton Live 12, an eight-shot
gallery, and a poster. All twenty-two products have one (Livecut Redux, Tract Form, Pole Field, Cutline, Torus Glide,
Strike Body, Lineage, Datum, Prism Vein, Valence, Continuum, Diptych, Conduit, Bench, Ligature, Aperture, Crestline,
Halide, Remanence, Tessera, Coriolis, Recoil — PRs #100–#110, #141–#155 and #314 onward). Everything here was learned making those; the bundled
scripts replace the scratch scripts that were lost to a reboot, so use them rather than rewriting.

## What "done" looks like

- `web/public/media/<slug>/<slug>-demo.mp4` + `.webm` (1920x1080, 30 fps, -15.5 LUFS) and
  `<slug>-demo-poster.webp`, plus `gallery/01..08-*.webp` (1:1 details 1920x1080 marked `detail: true`).
- A `<slug>` entry in `web/lib/media.ts` (copy the shape of the `datum` entry) and `cd web && npm test`
  passing (the media tests check every entry in `PRODUCT_MEDIA`, so there is no list to update).
- Captions, labels and alt text that are true of what is on screen and of the product (a reviewer checks them).
- One whole-change review, then a PR the user merges when they say so.

## What the founder wants to see (learned the hard way)

- Show what the product is best at. Effects and filters: long held notes with the modulation moving
  (the Pole Field video dropped its harsh "Neuro Chew" preset for this). Synths that generate their own motion:
  use the internal generator, not MIDI notes that fight it (Torus Glide uses Drone Hold, see products.md).
- The instrument must be audible. No breakbeats or extra voices under a tonal effect; keep the source up front
  (Prism Vein: Color ~0.5, its mix of the colour). No drones the captions don't explain (Datum's Ref Sub).
- Every caption claim must be checkable in the source or on screen ("12-voice", not "16-voice").
- Keep replies short and progress visible; the founder judges by what they can see and play.

## Pipeline

Run the commands below from the skill directory (`cd .claude/skills/hba-product-media`); the scripts find the
repo themselves. The worked configs in `examples/datum` (instrument) and `examples/prism-vein`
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

Three takes of 16 bars at 172 BPM, each a different preset showing a different view, engine or core, plus any
extra view you want (Datum added a Compose take). Pick presets that sound good — listen to the factory clips or
ask. Plan the 26-bar cut now (≈ 36 s): title + context on the session (wide), then a close and a 1:1 detail per
take, and the end card. The Datum and Prism Vein `video.json` EDLs are good templates.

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

### 4. Cut, master, encode

```bash
node scripts/captions.mjs <captions.json> <work>/edit/caps
~/.cache/hba-media/venv/bin/python scripts/build_video.py <video.json>
scripts/finish_video.sh <work> <slug>
```
Look at a contact sheet of the master (`ffmpeg ... select=eq(n\,N)+...,tile=3x3`) before encoding is final: check
every shot's framing, caption wrap, and that the detail crops show whole controls. Where no offset clears a word,
`cover` (in `video.json`'s take or a gallery item: `[x, y, w, h, colour]` boxes in content px) paints the fragment out.

### 5. Gallery and poster

```bash
~/.cache/hba-media/venv/bin/python scripts/make_gallery.py <gallery.json>
```
Writes the WebPs and the poster straight into `web/public/media/<slug>/`, a contact sheet, and the gallery entries
for media.ts. Aim for: two session shots (01 and 08), three full views, three 1:1 details.

### 6. Site, review, PR

Copy `<work>/edit/out/<slug>-demo.{mp4,webm}` into `web/public/media/<slug>/`, add the media.ts entry, run `cd web && npm test`. Then one review of the whole change by a subagent given the PNG
originals, the contact sheet, the automation per take and the product source — it has caught a wrong alt text,
a drone under a video, a chord label without its 9th and a false voice count. Fix what it confirms, then follow
`references/site-and-release.md` for branches, stacked PRs, merging and the Vercel deploy check.

## Website audio clips (factory/showcase)

Different from the video: six short rendered clips per product. Read `references/showcase-clips.md` before
changing them; the short version is real sources through the engine, no demo exciter, no drums under tonal
effects, notes inside the harmony the effect is given, and `build_showcase.py --product <slug>`.

## Reference files

- `references/live-control.md` — driving Live in the background, capture tools, and every failure seen so far
  (including the solved post-reboot display/window issue).
- `references/live-sets.md` — the set spec, what make_live_set.py does, lane offsets, state quirks.
- `references/products.md` — per-product notes: presets that worked, views, gating, quirks, window sizes.
- `references/site-and-release.md` — media.ts, tests, budgets, PR stacking, merging, deploy check.
- `references/showcase-clips.md` — re-making factory/showcase web clips.
