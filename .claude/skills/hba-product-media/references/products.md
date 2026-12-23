# Per-product notes

What was captured, what worked, and what to watch for. Window sizes are the plug-in window including its 19-pt
title bar; positions are where the sets put it (right half of a 2560x1440 display).

## Livecut Redux 3.0

Use [the performance edit](../../../../film/livecut/README.md) for the current film. Six offscreen editor takes
and the corresponding audio demonstrate one break at 172 BPM. The first pad slide, Reverse and Half time
play without narration. Check Hold with beats one and three left dry, then Classic and Phrase Player.
The export view selects 4B and shows where to drag. It does not show a transfer into Live.

### Archived Livecut Redux 2.2.0 capture (PR #100, re-cut #103, HBA-208, main cebd13f9)
- Effect on an audio track "Break" playing the license-clean break (`stem-break.wav`, a jungle break from the showcase
  StudioDrumKit). It cuts only while the transport plays, so no gate. No sidechain bus: lane offset 1. This older editor predates
  the 3.0 Pads and Classic views.
- preset2state exists (`scripts/preset2state/livecut-redux.cpp`): `@name`, `@modMatrix`, `@macroNames`,
  `@lane1Curve`/`@lane2Curve` (the two Motion modulators), then every parameter. State needs the root attribute
  `livecutState="3"` (profiles.json sets it; without it the plug-in loads defaults) plus `presetName`, `modMatrix`,
  `macroNames` and a `LivecutModCurves` child; `dropUnknownParams` strips the QA set's old PARAMs.
- Macros are host parameters 0-7 (`macro1`..`macro8`) and rest at 0 in every preset, so the set automates them.
- Takes (172 BPM, 16 bars): `modes` Break 172 Chopper on the Cut station's Mode tab, `procedure` stepped through the
  eight modes two bars each (0, 1/7 ... 1 at beats 7.92, 15.92 ...); `slice` WarpCut Drill on the Slice station's
  Envelope tab, `sliceAttack` 0 -> 0.5253 (20.0 ms) beats 8-16 and `repeatDecay` 0 -> 0.8 beats 20-28; `rush` Rush
  Drop on its Rush page, Push `macro1` 0 -> 1 beats 12-20, Grit `macro4` 0 -> 0.8 beats 18-26. `gainDb` slice +1,
  rush +0.5 evens the takes after mastering.
- Cut: modes wide 1-3 (title), wide 3-5 (context), close 5-11, detail 11-13, close 13-17; slice close 3-9, detail
  10-12; rush close 4-8, wide 13-15 (end).
- What each mode's page draws (Cut station, Mode tab): CutProc11, WarpCut, SQPusher, Bounce, Rush and Loops draw "The
  next two phrases, as it will cut"; Grain draws "Where grains may fall · time across, pitch up"; Tape draws "Speed
  across a cycle" (or "A stop's speed, then its spin-up" in Stops). Don't write that every mode draws its next phrases.
- The Recent Bars tiles' names lag the mode strip by up to a bar when the mode changes on a bar line: in the take B13
  read CUT11 (Grain cut it) and B15 GRAIN (Tape cut it), while B3-B11 were right. Likely a product bug (the tile takes
  the mode at capture start); never claim each tile names the mode that cut it.
- Kit editor 1280x800 (window 1280x819) at (1240, 540), title "Livecut Redux/Break"; background 0x09090b, accent
  #f97b43. The deck stations are AX buttons; the Motion tabs are not: Matrix is at (1197, 97) in the window frame
  (title bar included).
- Live's browser was open on its Plug-ins list (other makers' names), so the wide and session crops start right of
  it, as Diptych's: video `wide` [1136, 481, 3984, 2241], gallery `session` [1136, 419, 3984, 2241]. Closing Live's
  browser before the takes avoids this crop (HBA-2X9 and Cutline were shot that way).
- The wide shots' captions then sit over the deck's left column, whose cut-off text showed beside the box. Both wide
  takes (modes, rush) used the global `mask`, which paints that column out in the video's background colour:
  `[[2492, 1081, 116, 37, "0x2a2829"], [2480, 2068, 760, 550, "0x0b0b0d"], [2480, 1918, 420, 150, "0x0b0b0d"]]`
  (the first box is the capture badge).
- Capture badge (the macOS screen-sharing pill): in the .mov frames it is grey at x 2492-2602, y 1081-1116 on a
  0x2a2829 title bar (all three takes), masked as above. In the snap composites it is purple at x 2496-2627,
  y 1018-1057, over the window's rounded corner and the black rows under the title bar (title 0x302e2d): per-item
  masks [2496, 1018, 132, 38, "0x302e2d"], [2496, 1056, 132, 1, "0x000000"], [2496, 1057, 132, 1, "0x070708"], plus
  Live's colour behind the corner ([2496, 1016, 12, 4], [2496, 1020, 6, 2], [2496, 1022, 2, 2]; 0x323232 on the
  empty arrangement, 0x4e3641 over the slice clip). In p- stills the pill reaches content rows 0-1, so a detail at
  y offset 0 needs a cover [0, 0, 1920, 2]. Full views are clean with `trim: 4`.
- The editor background is 0x09090b in the PNG stills but decodes as 0x0b0b0d in the .mov (stage headers 0x111113
  vs 0x131215): use the .mov colours in `video.json` covers or the boxes show.
- Close-shot captions: `width` 540, alpha 0.97, bottom 69, so the box's top sits at y 692 and hides the deck's left
  column (mode name, description) whole; at width 480 the title showed above the box and the description past its edge.
- Details (content px): modes (0, 0) bars 11-13 (Loops; every tile named right) with covers [0, 920, 1920, 160] (the
  deck page, cut mid-title otherwise), [1880, 128, 40, 44] (M2), [1890, 612, 30, 146] (eighth tile), [1858, 280, 62,
  30, "0x111113"] (stage label); slice (640, 520) with [640, 520, 1920, 60], [640, 610, 240, 160], [640, 780, 240, 10],
  [640, 830, 110, 40], [640, 1515, 180, 65] (input-lane edge, cut tile, underline, "R 0.00 ms", "SOFT 0"); rush
  (640, 0) with [640, 135, 44, 40] ("nce" of Bounce), [640, 188, 168, 54] (Bars chip), [640, 612, 236, 142] (tile),
  [640, 840, 165, 40], [640, 930, 1920, 150] (the deck page).
- Gallery picks: 02 Bounce `at` 0.43 (at 0.40 the page title is mid-fade), 04/07 `at` 0.59 (Push 100, Grit 80, roll 8
  of 12), 05 `at` 0.67 (bar 11.8).

## Diptych (2026-12-07) — effect on dry stems; no QA set, the device is cloned from Pole Field
- Takes (172 BPM, 16 bars, one Diptych on an audio track, two macros automated; `cfg/gen_sets.py` in the work dir):
  `ladder` reese + 002 Hot Ladder (Serial, a driven Ladder 24 at 1.50 kHz into a Ladder 6 at 9.00 kHz; Close `macro1`,
  Reso `macro2`), `choir` saw fifths + 033 Twin Choir (Left/Right, Vowel at 300 Hz left and 1.40 kHz right; Vowel
  `macro1`, Chew `macro2`, which scales Mod 3, a 1/8 sine, onto both cutoffs through the matrix's `via`), `halo` chords +
  023 Halo Sides (Mid/Side, LP 12 on the mid, Comb- at 900 Hz on the side; Halo `macro2`, Sweep `macro5`, the Motion
  depth). Macros are host parameters `macro1`..`macro8`, resting at 0. Rejected: Slow Tide on the reese (its linked
  high-pass thins the bass for two of every four bars) and Jet Stream.
- profiles.json: `cloneFrom` Pole Field, root `Diptych`, `nameAttr` `presetName`, lane offset 4 (the sidechain bus).
  State: root attributes `presetName`, `modMatrix` and `macroNames` and a `DiptychModCurves` child with
  `lane1Curve..lane4Curve`; preset2state prints `@name`, `@modMatrix`, `@macroNames`, `@lane1Curve..@lane4Curve`.
- Editor 1280x800 pt (window 1280x819 at (1240, 540), captured at 2560x1638), title `Diptych/<track>`; background
  0x09090b, accent #b1a936 (sampled); Filter 2 is drawn in lilac. It opens on the Filter 1 station. The station plates
  (Filter 1, Filter 2, Circuit, Follow, Output) are AX buttons (Circuit was element [16] of the plug-in window); the
  Motion tabs are raw clicks in the window frame: M1 (806, 97), Matrix (1198, 97). Pages shown: Motion Mod 1 (ladder),
  Circuit (choir), Motion Matrix (halo).
- On load Live shows the set's automation as overridden (grey envelopes, Re-Enable Automation lit): AX-press
  "Re-Enable Automation" (element [25] of Live's main window in Live 12.4.16) before the take and confirm the
  envelopes are red. The cause is a device state with no `hostProgram` (HBA-209); see live-control.md's
  "Re-Enable Automation".
- In Live a Filter Level of 0 dB reads "+0.0000007 dB" on the Filter 1/2 pages (the offline snapshot shows 0.0), a
  product display bug, so Hot Ladder was recorded on the Motion page instead.
- Live's browser was open and wide (its Name column lists third-party vendors), so the wide and session crops start
  right of it: video `wide` [1136, 481, 3984, 2241] (mov frames), gallery `session` [1136, 419, 3984, 2241] (snap
  composites, 62 px higher). They lose the ruler but keep both automation lanes and the whole plug-in window. Badge
  masks: the active plug-in window's title bar is lighter than Livecut's 0x2f2d2c, so that colour showed as a dark
  patch: video [[2492, 1078, 140, 40, "0x363334"]], gallery [[2480, 1012, 160, 44, "0x3d3b3b"], [2480, 1056, 160, 4,
  "0x09090b"]] (the composite badge runs to y 1057, four rows past Livecut's mask; the second box paints the editor's
  top rows back to its background). Sample the title bar in a frame before reusing either.
- No 1:1 detail of this editor is clean on all four edges: the stage (response graph and Circuit panel) and the deck
  page together are taller than 1080 px and the graph spans the width. Used: ladder (640, 278) (the graph's header and
  its left end cut), choir (640, 0) (the graph's "SMALL SIGNAL" heading cut at the left, the Circuit page's graph top
  at the bottom), halo (576, 520) (the full sixteen-route list and the macro bar from Dark; the stage cut at the top).
- Halo Sides is wide by design: L/R correlation -0.5 and the side 5 dB over the mid in the take, so it thins in mono.

## Tract Form (PR #101; re-shot 2026-12-08 on main cebd13f9, HBA-208, version 3.0.0)
- Bass alone, no drums (the founder wants the instrument audible): one Tract Form on a MIDI track per take, playing
  the showcase roller line (`factory/showcase/clips_tract_form.cpp`, without its pitch bends) or a line of long notes
  (F, Ab, F, C, Bb) tiled over 16 bars. The showcase talker line has a Gb (F Phrygian), so captions say "a bass line
  in F", never "F minor". Lane offset 1.
- Takes (`~/.cache/hba-media/work/tract-form/v2/cfg/gen_sets.py` writes the sets): `tract` Throat Formant on the Tract
  page, long notes, Morph X 0.1 -> 0.9 bars 5-9, held to 11, 0.15 at 14, Morph Y 0.2 -> 0.85 by bar 4, held to 11
  (Morph X/Y are host parameters; Live drags the X/Y puck itself); `sub` Soft Bounce Reese on the Sub page, roller,
  Bounce `macro2` 0 -> 0.9 by bar 9, Motion `macro5` 0 -> 0.8 by bar 7, 0.3 at 13; `matrix` Dark Techstep Roller on
  the Motion Matrix, roller, Notch `macro2` 0 -> 0.85 bars 3-8, Open `macro1` 0.1 -> 0.85 bars 9-13. Presets route
  and name all eight macros (rest 0). The Tract tapes read Morph X 90 / Y 85 at bars 9-11; the stage header's X/Y
  includes Mod 1's sway (X 100), so quote the tapes.
- Cut (26 bars, 36.3 s): tract wide 1-3 (title), wide 3-5 (context), close 5-9, detail 11-13 (both morphs moving);
  sub close 5-9, detail 9-11; matrix close 5-9, close 11-13, detail 13-15; tract wide 13-15 (end). Over those bars
  tract -21.4 LUFS, sub -23.7, matrix -22.9: `gainDb` sub +2.3, matrix +1.5.
- The caption font draws "×" tiny: write "2.5 times the note", not "×2.5".
- Close-shot captions (tract, sub, matrix): `width` 520, alpha 0.97; at 480 a letter or two of the deck's
  description line showed past the box. The Matrix caption's title is "48 route slots": "Forty-eight route slots"
  wrapped to four lines and made the box tall enough to cut the Voices station label.
- State: root `TractForm` has no version attribute, but without `modMatrix` the plug-in loads default routes: root
  attributes `presetName`, `modMatrix`, `macroNames` (one per line) and `lane1Curve..lane6Curve` (Mod 1..6, on the root).
  preset2state prints `@name`, `@modMatrix`, `@macroNames`, `@lane1Curve..@lane6Curve`.
- Editor 1280x800 (window 1280x819) at (1240, 540), title `Tract Form/<track>`; accent OKLCH hue 194 (#07c4c3 in
  captions, computed). It opens on the Play station; the Motion tabs (Mod 1.. Matrix) are at y 99 in the window frame:
  Mod 1 x 611, Mod 2 x 662, Matrix x 1218. The stations (Play, Voices, Tract, Fold, Filter, Sculpt, Sub, Output) are at
  y about 449, x 211, 333, 456, 579, 701, 824, 946, 1069.
- Live's browser was open on its Plug-ins list (other makers' names): the wide and session crops start right of it,
  as Peak Mantle's: video `wide` [1146, 528, 3894, 2190], gallery `session` [1146, 466, 3894, 2190]. Closing Live's
  browser before the takes avoids this crop (HBA-2X9 and Cutline were shot that way).
- The wide shots' captions then sat over the deck's left column, cut off beside the box. The `tract` take (both wide
  shots) has its own `mask`, which repeats the badge boxes and paints the column out in the video's background:
  `[[2496, 1080, 108, 2, "0x474546"], [2496, 1082, 108, 36, "0x363334"], [2482, 2054, 750, 560, "0x0c0b0e"]]`.
- Capture badge: in the .mov frames the title bar is rows 1080-1081 0x474546 and 1082-1117 0x363334, badge x
  2496-2600: global mask [[2496, 1080, 108, 2, "0x474546"], [2496, 1082, 108, 36, "0x363334"]]. Stills (f-*.png) sit
  62 px higher, title bar 0x3d3b3b, purple pill x 2496-2627 y 1018-1057: mask [[2496, 1018, 134, 38, "0x3d3b3b"],
  [2496, 1056, 134, 1, "0x000000"], [2496, 1057, 134, 1, "0x070708"]]. In p-*.png the pill reaches two rows into
  the content: `"trim": 2`.
- Details at (640, 520), the only offset (the content is exactly 2560x1600), cut the Voices station, the deck
  description's first line and macro slot 3, and take in the window's rounded bottom-right corner. Covers (content
  px): [640, 685, 135, 118, stage], [640, 803, 135, 2, axis line], [640, 805, 135, 85, bg], [640, 1090, 60, 60, bg],
  [640, 1505, 175, 65, bg], [2500, 1560, 60, 40, bg]. Video colours: stage 0x0c0e10, axis 0x252628, bg 0x0c0b0e;
  gallery: stage 0x0a0c0e, axis 0x2a2b2c, bg 0x09090b.

## Backplane (2026-12-08) — effect on dry stems; no QA set, the device is cloned from Livecut Redux
- STN / 3-Band / M/S + Sub / Parallel split into three lanes of two module slots, then master and limiter. Editor
  1280x800 pt (window 1280x819 at (1240, 540), captured at 2560x1638), title `Backplane/<track>`; background 0x09090b,
  accent #1eb0f8 (OKLCH hue 238 through `oklchArgb`). It always opens on the Split page. The station plates are raw
  clicks (no AX node, confirmed in Live) at window y 453: Split 109, Lane A 286, Lane B 463, Lane C 640, LUT Lab 817,
  Master 994, Motion 1171; the stage's lane rows also open a lane page.
- Takes (172 BPM, 16 bars, one Backplane on an audio track, two macros automated; set specs in the work dir's `cfg/`):
  `stn` break + 13 Drum Bus Snap Bench on the Split page (Balance `macro5`: sines down, transients and noise up;
  Chirp `macro2`, the transient lane's Trans Chirp), `lane` reese + 07 Reese Z-Plane Furnace on the Lane B page
  (Formant `macro2`, Morph `macro4`), `lut` chords + 30 West-Coast Fold Bench on the LUT Lab page (Pedal `macro2`,
  capped at 0.6 because it turns fizzy above; Morph `macro4`). Macros are host parameters `macro1`..`macro8`, resting
  at 0. Rejected: Chirp macros on pads (no change), Bode Shift and SAV presets on the chords (chroma r under 0.3).
- profiles.json: `cloneFrom` Livecut Redux, `cid` `ABCDEF01-9182FAEB-48626D75-426B706C`, root `Backplane`, `nameAttr`
  `BackplanePresetName`, lane offset 1. State: root attributes `modMatrix`, `macroNames` (one per line), `lutCurve`,
  `lane1Curve..lane6Curve` (no child node, no version). preset2state prints Quality and Audition at their defaults
  (applyPreset skips them; a non-zero Audition plays the built-in loop instead of the track).
- bn-render only plays built-in loops; to measure a preset on a stem, run `bn::Engine` directly (the work dir's
  `tools/stem_render.cpp`). Offline the takes ran +3 to +5 dB over dry with the limiter holding -0.3 dB.
- On load Live shows the set's automation as overridden, as for Diptych: AX-press "Re-Enable Automation" (element
  [25] in Live 12.4.16) before the take and confirm the envelopes are red. Screen Sharing took focus back after the
  wrench clicks; re-activating Live with `open -a` until `lsappinfo` names it brought it back.
- Live's browser was open, so the wide and session crops are Diptych's: video `wide` [1136, 481, 3984, 2241],
  gallery `session` [1136, 419, 3984, 2241]. Badge masks were sampled per take, as for Diptych (the stn window was
  inactive, so its title bar is darker): video [[2492, 1078, 140, 40, "0x2a2829"]] (all wide shots are stn); gallery
  lut [[2490, 1018, 142, 39, "0x3d3b3b"], [2490, 1057, 142, 3, "0x09090b"]], stn the same with "0x302e2d" (Diptych's
  2480/1012 box stuck out above the window's rounded corner as a square step).
- No 1:1 detail is clean on all edges: every 1920x1080 crop of the 2560x1600 editor holds the lane rows and the deck,
  which span the width. All three use (640, 520), which keeps the deck graph and every value tape whole and cuts the
  slot-1 names and the deck's left text at the left edge. The Lane B deck title is truncated by the editor itself
  ("...(DRIVE/VOICING/FOLI") and sits in every crop of that page.

## Pole Field (PR #104; re-shot on the studio kit 2026-12-02)
- Effect on long-note stems: reese (Ocean Phase Halo, Morph page), chords (Free Drift Choir, Motion 1 page), saw
  fifths (Side Phase Halo, Matrix page). Founder: drop "Neuro Chew" (harsh); long notes with modulation are where it
  shines. Automated macros only (host parameters 0-7: `macro1`..`macro8`, normalised): Halo `macro2` Sweep and
  `macro6` Tide, Choir `macro3` Shimmer and `macro6` Drift, Side Phase `macro1` Spiral and `macro4` Phase. The
  Motion modulators run on their own (Free/Sync per preset); the first 40 parameters are the automatable ones.
- Lane offset stays 4: the sidechain bus is unchanged, and SelectedEnvelope is the index in the set's `params`
  plus the offset, so the new parameter order does not move it.
- State (2.x, no `format` gate: `setStateInformation` only needs the root tag `PoleField` and fills missing PARAMs with
  defaults): root attributes `presetName`, `modMatrix` (JSON, every slot) and `macroNames` (JSON array), a
  `PoleFieldModCurves` child with `lane1Curve..lane4Curve` (the Motion curves), plus the PARAMs. A QA set from 1.x
  carries old PARAMs; `dropUnknownParams` removes them. preset2state prints `@modMatrix`, `@macroNames`,
  `@lane<N>Curve`. Check the load in the editor: the preset name, the macro names and the route badges (M1, SLD...)
  appear next to Morph X/Y/Z, Freq, Transform and Spread.
- Kit editor 1280x800 (window 1280x819) at (1240, 540); background 0x09090b, accent #c582e3 (197, 130, 227).
  It opens on the Morph page. The tabs along the top right are not in the AX tree; a raw `app_click` in this session
  from a subagent was refused as "background"; the parent session clicked the deck-page tabs in window coordinates (frame
  1280x819, title bar included): M1 (807, 97), M2 (~841, 97), Matrix (1197, 97). The station row (Morph, Filter, Drive,
  Sub, Follow, Imprint, Output) are AX buttons [9]..[15].
- Pole Field's output needs sound at the input; the 22.3 s stems cover 16 bars at 172 BPM.
- macOS 27 draws a purple capture-indicator badge in the title bar of captured windows (top-left of the plug-in and of
  Live's main window). Full views and details crop the title bar; wide and session shots paint it over with the
  title bar's gray (`mask` in video.json and gallery.json: [x, y, w, h, colour] in capture pixels). The mov frames put
  the plug-in window at y 1080 (the log's rect), the snap composites at y 1014: use a different mask y for each.
- The Choir take started late (Stop/Stop/Play sent after a screenshot), leaving 12.6 bars: cut only bars 1-12 of it.

## Cutline (PR #105; re-shot 2026-12-08 on 3.x, HBA-208; 4.0 treatment 2026-12-11, HBA-288) — examples/cutline
- MIDI track with no notes: the grid plays, through Cutline's own kit (8 lanes, each a drum synth: Oscillator,
  Resonator, Noise, Metal or Clap) with `audition` on (the default). The Slicer's stab synth sounds only with a clip of
  held chords. There is no run parameter: the sequencer plays only while Live's transport plays, so a set needs no
  gate; keep `padTouch` 0 at beat 0.
- 4.0 takes (v3, shipped in HBA-288): Darkstep on the Groove page with `density` and `swing` automated; Electro on
  the Kit page (Kick) with Zap (`macro5`, the kick's Sweep Time x4 and Sweep +14.4 st) and Drive (`macro6`, the bus
  drive); Ragga on the Play page with `padTouch`/`padProgram`/`padX`/`padY`. Specs and the cut's configs in
  examples/cutline (`set-grid`, `set-kit`, `set-play`); the work dir's TAKES.md has the timelines. Takes measured
  -37.7 to -38.5 LUFS, the drop 4 dB under by design, so `gainDb` is empty. The Kit page's Sweep tapes show the
  base value with M5's range bracket while Zap moves. The 3.x set specs (`set-rollers`, `set-amen`, `set-slicer`)
  are kept for their presets' history only.
- Editor 1280x800 (window 1280x819) at (1240, 540) in v2. The 4.0 sets ask for (1175, 610); macOS keeps the window
  above the Dock, so it opens at (1175, 559), and a pointer parked at screen (1514, 662) rests on editor (339, 84),
  the gap between "4 bars" (x 226-330) and "Pattern" on every page; editor (274, 84) is inside "4 bars", which lights.
  Background 0x09090b, accent #7ea2f4. Its state needs `format="3"` and, from 4.0, `kit="1"` (without it, and with no
  `keysMode` PARAM, a session counts as pre-4.0 and loads with Keys off), plus `grooveBank`, `modMatrix`, `macroNames`
  and `lane1Curve`/`lane2Curve`; profiles.json writes them all, and `dropUnknownParams` drops the 17 ids the 3.0-era
  QA device holds that 4.0 lacks (`lane1On`, `motion`, ...). Give each track `"attrs": {"hostProgram": "<n>"}`, n the
  preset's 0-based line in `presets/programs.txt`, so Live opens with the automation live (HBA-209).
- It opens on the Groove page. The pages along the stage's foot aren't in the AX tree: one `app_screenshot` of the
  plug-in window, then a raw `app_click` at y 455 (window frame, title bar included): Groove 122, Fill 247, Lanes 371,
  Kit 496, Play 621, Slicer 745, Output 870 (4.0, seven stations; 3.x had six at y 452: 130, 270, 410, 550, 690,
  830). Check a page off screen first: `cl-ui-snapshot --script` with `down X Y` / `up X Y` at the click less 19 pt.
- Automate choice parameters at the middle of each value's band: index/(count-1) can land one value low
  (padProgram 0.2 played Repeat, not Roll; scene 1/3 happened to work). Mid-band values: padProgram Repeat 0,
  Roll .22, Density .42, Rate .62, Drop .81, Fill 1; slicerStyle Stab Chop 0, Strum / Flam .3, Break Arp .55. The pad
  draws the zones of the `padProgram` parameter (not a pad-MIDI note's program), so automate it with the touch.
- Live's browser was closed. In the 4.0 takes the plug-in window spans x 2350..4910, y 1118..2756 px in the .mov
  (title bar 1118..1155, content from 1156), below Live's window (y 60..2729; title text rows 76..100). Crops: video
  `wide` [402, 102, 4718, 2654], gallery `session` [402, 42, 4718, 2654] (f- composites run 2880 rows, y = mov y - 60,
  and hold the window's foot). Live's title-bar badge and top corners fall outside the crop.
- Masks per take (video, mov colours) and per session item (gallery, f- colours), all in examples/cutline: the
  plug-in's badge as three stepped boxes from x 2363 (gallery 2365) over its title bar's own colour (video grid 0x292929 under a
  0x39363a border row, kit and play 0x363334 under 0x494446; gallery grid 0x2f2e2d, play 0x3c3b3b, plus two rows
  0x000000 / 0x070708 at f- y 1096); the Info View text cut at the left edge, video [402, 2280, 78, 34, "0x3e3e3e"] +
  [402, 2314, 78, 130, "0x303030"], gallery [402, 2220, 78, 34, "0x464646"] + [402, 2254, 78, 130, "0x363636"]; Live's
  status line ("End: 17.1.1 ...", its first letter cut), video [402, 2674, 480, 37, "0x303030"], gallery [402, 2614,
  480, 38, "0x363636"]; and
  the strip below Live's window either side of the plug-in plus its rounded bottom corners, one row per box
  (video 0x252525, gallery 0x2a2a2a), measured from a decoded frame.
- Details (content px): kit and play at (560, 508), the top in the gap above the closed-hat lane (at 520 its top 4 px
  were cut), covers [560, 508, 30, 257] (the cut cell), [560, 940, 166, 540] and [560, 1500, 10, 80]; the grid at (0, 2)
  with [0, 930, 1920, 152] (the deck), [1864, 220, 56, 560] and [1890, 826, 30, 100]. No badge cover is needed in the
  .mov; in p- stills the badge reaches content rows 0-1, so `trim` 2 and the grid detail starts at y 2. Cover colours
  differ: the .mov's editor is 0x0c0b0e (cells 0x0f0f11), the PNGs' 0x09090b (cells 0x0b0c10); `bg` 0x0c0b0e for the
  close frames and the poster.
- Close-shot captions: `width` 560 (grid, kit) and 520 (the pad), `bottom` 78, `alpha` 1, a one-line title and a
  three-line description: the box (y 743..1001 in the frame) then covers the deck's left text column below its
  heading; a two-line title runs up over the stations.
- 3.x (v2) cut, levels and timelines: rollers wide 1-3, 3-5, close 5-9, detail 9-11; jungle close 3-5, 7-9, 9-11,
  detail 11-13; slicer close 3-7, detail 9-11, close 13-15; rollers wide 15-17; LUFS rollers -27.9, jungle -26.0,
  slicer -31.5 (`gainDb` jungle -2.0, slicer +3.5). The slicer's detail is on Strum / Flam (Break Arp greys the strum
  picture). No take showed the Motion page, so gallery 07 (motion-build) was patched from the old crop.

## Phase Weld (2026-12-08) — a cross-track effect keyed by a second track; no QA set, the device is cloned from Pole Field
- Every take is two audio tracks: Phase Weld on track 1 and the key on track 2, routed by the set's `"sidechain"`
  track option (live-sets.md). Real Live sidechain, not the Peer Field Bus: Live delay-compensates the 2151-sample
  (2x Studio) latency, and the 0° sub lock needs the key sample-aligned. Peer fallbacks (a second Phase Weld on the key
  track with Send Bus Peer 1 and Mix 0, the featured one on Trigger Peer 1) are in the work dir's `cfg/set-*-peer.json`.
  In Live the key is arriving when the device's sidechain section shows the track and "Post FX", the KEY chooser and
  the macro bar read "Sidechain", the amber KEY trace moves and the "NO KEY AUDIO YET" strip is gone.
- Takes (172 BPM, 16 bars, two macros automated; macros `macro1`..`macro8` rest at 0): `lock` F1 sub keyed by an F1
  kick + 007 0-Deg Kick-Sub Lock on the Sub Phase page (Punch `macro6` 0 → 0.8 over beats 16–28, hold, → 0.4 by 48;
  SubCarve `macro3` 0 → 0.6 over 44–56); `carve` reese keyed by the break + 026 Neuro Break Carve on the Field page
  (Magnet `macro1` 0 → 1 over 16–28, hold to 44, → 0.2 by 60; Air `macro8` 0 → 0.8 over 32–44); `part` chords keyed
  by a centred mono lead + 006 Chord Curtain Part on the Parting page (Focus `macro2` 0 → 1 over 16–28, back to 0 by
  44; Contour `macro5` 0 → 0.7 over 32–44). Stems: `build_stems.sh <dir> 172 kick sub lead`.
- The lock needs the kick's tail on the sub's note: `stem-kick` and `stem-sub` are both F1. A drum-kit kick with a
  49 Hz tail under a moving sub gave coherence 0.25 and no lock. SubCarve also turns Phase Trim off 0°, so from bar 13
  the radar reads ALIGNING; it comes in last for that reason. On screen at bars 5–12 the radar reads LOCKED 0°.
- Magnet takes 026's Force from Repel −72 % to Attract (+22 % at Magnet 94): the force-field header and the green
  line follow, but the Field deck's title ("Repel Carve") and the Force tape show the base value. Caption only what
  the header and the line show.
- profiles.json: `cloneFrom` Pole Field, `cid` `ABCDEF01-9182FAEB-48626D75-50687764`, root `PhaseWeld`, `nameAttr`
  `PhaseWeldPresetName`, lane offset 4 (sidechain bus). State: root attributes `modMatrix`, `macroNames` (one per line)
  and `lane1Curve..lane6Curve`, plus PARAMs; choices are indices (`triggerSource` 0 Sidechain, 1 Self, 2–5 Peer 1–4;
  `peerSendBus` 0 Off, 1–4). cd-render plays only audition scenes; to measure a preset on a stem with its key, run
  `cd::Engine` directly (the work dir's `harness/cd_take.cpp`).
- Editor 1280x800 pt (window 1280x819 at (1240, 540), captured at 2560x1638), title `Phase Weld/<track>`; background
  0x09090b, accent #48c063 (OKLCH hue 148 through `oklchArgb`). It opens on the Field station. The station plates
  are raw clicks at window y 453: Field 108, Parting 286, Sub Phase 463, STN & Glue 640, Peer Bus 816, Master 994,
  Motion 1171.
- Live's browser was open, so the crops are Diptych's: video `wide` [1136, 481, 3984, 2241], gallery `session`
  [1136, 419, 3984, 2241]. The part take's Info View shows hover help, so the session shots are lock and carve.
  Badge masks were sampled per take, because the title bar is lighter in the active window: video [[2490, 1081, 140,
  37, "0x363334"]] (all wide shots are lock); gallery lock [[2490, 1018, 142, 38, "0x3d3b3b"], [2490, 1056, 142, 4,
  "0x09090b"]], carve the same with "0x302e2d" (its window was inactive). One row more of title bar leaves a step
  in its lower edge.
- Details: lock (640, 0) (radar, peer panel, stations; the force-field's left half cut), carve (0, 0) (KEY chooser
  and the whole force-field), part (640, 412) (the parting curve and its values over the foot of the force-field; the deck's left text
  cut). At (640, 520) the macro bar is in the crop and macro 3 reads "UBLOCK"; 640 is the largest x offset, so leave
  the macro bar out.
- Focus at 1.0 takes 006's Parting from 92 % to about 0 (the route is −0.92): the readout passes 30 % at bar 7 and
  reads 1 % at bar 8. Caption the figure the shot rests on, not one it passes.

## Orbit Tension — a four-node cross-feedback effect on dry stems; no QA set, the device is cloned from Pole Field
- Four nodes (A-D), each any of eight engines, wired Serial / Dual / Quad / Cross, with Morph and Swirl as global
  inputs to every node (the stage's Orbital Morph Arena: X Morph, Y Swirl). Takes (172 BPM, 16 bars, two host
  parameters automated directly, not macros: the macros pile width and tilt routes onto every move; specs and
  `gen_sets.py` in the work dir's `cfg/`): `phaser` reese + 02 Phaser-DDL Neuro Split on the Node C page (`morph`
  0.26 -> 0.85 over bars 3-8, back to 0.5 by 15; `swirl` 0.44 -> 0.8 over bars 9-12); `cavity` saw fifths + 04
  Cross-FB Acid Cavity on the Node A page (Scale `nodeARate` 0.48 -> 0.85 over bars 3-8; Peak `nodeADepth` 0.84 -> 1.0
  over bars 9-12); `halo` stabs + 35 Slow Orbit Halo on the Node B page (Contour `nodeBFeedback` -60 % -> +90 % over
  bars 5-8, the picture's heading turning from GATED SLAM to REVERSE SUCTION; Size `nodeBRate` 0.88 -> 0.4 over bars
  10-12). Every node parameter is linear: normalised = real, or (real + 1) / 2 for the bipolar ones.
- Presets with an audible Van der Pol node (01, 03, 05, 13) keep oscillating at -8 to -13 dBFS after the input stops,
  for as long as the engine runs (offline, 12 bars of silence after the stem), so they drone in Live after Stop: keep
  them out of a take. 04 (Van der Pol on Node C at 60 %) leaves a -90 dBFS residue, inaudible. Raising 04's Spiral to
  +85 % with Bus Drive at 85 %, or Spiral and B to A both to +90 %, makes it sustain at -17 to -19 dBFS after the
  input too. The energy tank never engaged on these takes (tank headroom 100 %), and Freeze cuts the halo's input, so
  on stabs it held less than the open halo did.
- The preset files' numbers are not the editor's: 02, 04 and 35 show as 022 Phaser-DDL Neuro Split, 019 Cross-FB
  Acid Cavity and 002 Slow Orbit Halo. Captions and alt text use the editor's names.
- Mod 1 also drives Morph (phaser) and Scale (cavity), so the orb readout and the deck headings (the Phaser-DDL's
  delay times, the cavity's three resonances) swing around the automated value: Morph's tape reads 85 % while the
  heading shows 267 / 178 ms, but the cavity heading at Scale 85 % read 330 / 982 / 9932 Hz in one bar and
  483 / 1440 / 14568 Hz in the next. Quote the tapes in captions; quote a heading only for the frame it is on (alt
  text).
- `co-render` plays its own test signals; to measure a preset on a stem with host-parameter lanes, run `co::Engine`
  directly (the work dir's `tools/co_take`, which also prints per-bar peak, RMS, L/R correlation, tank headroom and
  limiter reduction). The three takes peak at -5.0, -4.4 and -0.7 dBFS offline with no limiting.
- profiles.json: `cloneFrom` Pole Field, `cid` `ABCDEF01-9182FAEB-48626D75-4F726274`, root `OrbitTension`, `nameAttr`
  `presetName`, lane offset 4 (a disabled sidechain input). State: root attributes `modMatrix` and `macroNames` (JSON)
  and a `OrbitTensionModCurves` child with `lane1Curve..lane4Curve` (presets call them `mod1Curve..mod4Curve`), plus the
  PARAMs (121; `setStateInformation` adds missing ones at their defaults). preset2state prints `@name`, `@modMatrix`,
  `@macroNames`, `@lane1Curve..@lane4Curve`. A set whose lane does not start at the preset's value sets the PARAM in
  the track's `state` too, so the editor reads the lane's first value before Play (the halo take's Contour).
- Editor 1280x800 pt, title `Orbit Tension/<track>`; background 0x09090b, accent #909afe (OKLCH hue 278, sampled). It
  always opens on Node A. The seven stations are Hotspots (AX buttons named for the station and its value, e.g.
  "Node C Phaser-DDL  86%") at window y ≈ 428: x ≈ 139 Node A, 306 Node B, 473 Node C, 640 Node D, 807 Routing, 974
  Tone, 1141 Output. The Motion pages have no tab or station. Don't click the arena
  (dragging the orb writes Morph and Swirl, and presets with Spring armed spring them back), the Latch / Sync /
  Freeze pads, the topology or engine tokens, Mutate or the preset arrows: each changes the sound.
- Capture: plug-in window (1240, 540, 1280, 819) in every take, Live's browser open, so the crops are Lumenverb's:
  video `wide` [1136, 481, 3984, 2241], gallery `session` [1136, 419, 3984, 2241]. Masks sampled on these takes:
  video [[2494, 1080, 136, 38, "0x2a2829"], [5040, 2096, 63, 128, "0x303030"]]; gallery [[2494, 1018, 136, 38,
  "0x302e2d"], [2494, 1056, 136, 1, "0x000000"], [2494, 1057, 136, 1, "0x070708"], [5040, 2034, 63, 130,
  "0x363636"]] (the composite badge's last two rows sit on the editor's top edge, which is black, not the
  background). The editor's background is 0x0c0b0e in the takes' frames and 0x09090b in the p- stills, so video
  `bg` and video covers use the first, gallery covers the second.
- No 1:1 detail is clean: the deck page's description and engine tokens run to x ≈ 690 px, every station row and
  macro bar span the width, and the maximum x offset is 640. Used: the arena at (0, 0), covering [0, 915, 1920, 165]
  (the deck), [1780, 700, 140, 215] (the Tone station), [1836, 180, 84, 540] (the console's left edge) and
  [1860, 40, 60, 32] (the top bar's cut "CPU"), plus in the gallery [16, 0, 140, 2] (the badge's last rows, black
  then 0x070708); deck pages at (640, 520), covering [640, 520, 1920, 195] (the stage), [640, 716, 135, 200] (the
  Node B station fragment), [640, 1100, 75, 50] (the description's last word), [640, 1280, 30, 70] (the engine-token
  underline) and [640, 1490, 180, 110] (macro 3), plus in the video [2520, 1570, 40, 30] (the window's rounded corner,
  where Live's grey shows; the p- stills have black there).
- Cut (43 s): phaser wide 1-3 (title), phaser close 3-9, phaser arena detail 9-11, cavity wide 1-3 (context), cavity
  close 3-9, cavity detail 10-12, halo close 4-10, halo detail 10-13, phaser wide 13-15 (end). The takes measured
  -26.6 (phaser), -27.8 (cavity) and -29.5 (halo) LUFS over their close shots: `gainDb` cavity 1.0, halo 2.9 put the
  three within 0.4 LU in the master. A close shot that opens on the bar the automation starts shows the start value
  for less time than the caption takes to fade in, so the phaser and cavity captions quote only where the control
  arrives; the halo shot opens a bar before its lane moves and quotes both ends.

## Peak Mantle — a loudness chain on dry stems; no QA set, the device is cloned from Pole Field
- Chirp → 3-band OTT → 24-band Bark clipper → limiter, in Precision (256 smp) or Direct (0 smp). Takes (172 BPM, 16
  bars, two parameters automated; specs and `gen_sets.py` in the work dir's `cfg/`): `ott` break + Neuro Snap on the
  Multiband page (OTT Depth 0.42 → 1.0 over bars 5–8, Drive `macro3` 0 → 0.8 over bars 10–12); `chirp` reese +
  Dispersive Weight on the Chirp page (Dispersion 0 → 0.88 over bars 4–7, Drive `macro3` 0 → 0.7 over bars 10–12);
  `master` a premaster mix + Streaming Glue on the Clip page, Bark 24 tab (Input +0.7 → +7 dB over bars 3–6, `inputGain`
  normalised (dB + 24) / 48; Auto-Gain off, then on at bar 9). Macros are host parameters `macro1`..`macro8`, resting at
  0.
- Stems: no stock stem is a mix, so `master` plays the work dir's `stems/stem-mix.wav` (0.75 break + 0.6 reese + 0.35
  chords, peaks −6 dBFS, −18.9 LUFS). cr-render plays only its built-in test signals; to measure a preset on a stem, run
  `cr::Engine` directly (the work dir's `tools/cr_take.cpp`, which also prints the engine's meters per bar). Its render
  matched every Live take bar for bar within 0.1 LU of a constant offset (the work dir's `tools/compare_take.py`), so
  offline peaks and loudness can back a caption.
- Drive is the honest macro (Neuro Snap: crest 11.5 → 8.7 dB with LUFS within 1.4 LU; Dispersive Weight: 8.8 → 5.3 dB
  within 0.8 LU); OTT Depth 0.42 → 1.0 and Dispersion each move loudness about 0.1 LU. Squeeze (`macro2`) lowers
  loudness 3 LU and raises crest, and Snap (`macro6`) on bass presets drops it 2–3 LU: avoid both for a take. With Auto-
  Gain on, Streaming Glue and Transparent Ceiling play back within 0.1 LU of the input; presets with a negative Output
  trim (Club Loudness −1.4 dB, Bark Polish −2.8 dB) sit that much under it, because Output follows Auto-Gain.
- CHIRP Δ (and the Chirp page's CREST) compares the chirp's smoothed input and output peaks: on a held reese it reads
  0.0 most of the time and dips to a few dB on transients. Caption a reese's chirp by its flat 0.00 dB and steady
  loudness, not by crest. Delta is not automatable (a setup parameter, session-only): click it or leave it out.
- profiles.json: `cloneFrom` Pole Field, `cid` `ABCDEF01-9182FAEB-48626D75-506B6D74`, root `PeakMantle`, `nameAttr`
  `presetName`, lane offset 4 (sidechain bus). State: root attributes `modMatrix` and `macroNames` (JSON) and a
  `PeakMantleModCurves` child with `lane1Curve..lane4Curve`, plus the PARAMs (117; `setStateInformation` adds missing
  ones at their defaults). preset2state prints `@name`, `@modMatrix`, `@macroNames`, `@lane1Curve..@lane4Curve`.
- Editor 1280x800 pt, title `Peak Mantle/<track>`; background 0x09090b, accent #f48221 (OKLCH hue 54). It opens on the
  Chirp station; station plates sit at window y ≈ 451 (x ≈ 176 Chirp, 408 Multiband, 641 Clip, 873 Limit, 1106 Output),
  the Matrix tab at (1198, 97), the preset name (which opens the Library) at (640, 47); the Multiband page opens on its
  Xover tab ("257-TAP FIR CROSSOVER" in Precision), the Clip page on Transfer, with Bark 24 at about (823, 499).
- The footer reads `<LUFS> · <latency> smp · Glide <ms>`: the last figure is Key Glide, not latency.
- Crops (plug-in window at (1240, 540), Live's browser open): wide `[1146, 528, 3894, 2190]` and session `[1146, 466,
  3894, 2190]` start right of the browser with the ruler's 0:00 whole and end at the window's right edge. Every deck
  page's description line runs to about x 320–350 pt, so a detail's left edge has to fall in a word gap (the work dir's
  `tools/inkcols.py` lists the text columns): Clip and Output pages at offset x 616, Chirp at 640, all at y 440, which
  drops the macro bar. A shot whose caption names a macro needs the macro bar, so Drive is a close shot, not a detail.
  The last word of the description line still pokes past x 616 ("ADAA2" on Clip, "glide." on Output): the take's
  `cover` box `[616, 1112, 90, 28, "0x09090b"]` (Output: width 66, height 32) paints it out in the editor's black.

## Nitride — a polyphonic instrument; no QA set, the device is cloned from Tract Form
- Wavetable Osc A, thru-zero FM Osc B, two nonlinear filters with an inter-stage shaper. Takes (172 BPM, 16 bars, a MIDI
  clip each; specs and `gen_sets.py` in the work dir's `cfg/`): `wave` 56 Crystalline Horizon on the Osc A page (Fm9,
  Dbmaj7, Ebadd9, Cm7 two bars each; Wave Pos 10 → 90 % from bar 3 to bar 9, Warp +24 → +80 % from bar 9 to bar 13);
  `fm` 22 Zero Chimes on the Osc B page (the same chords as eighth-note arpeggios; TZ-FM Depth 20 → 95 % from bar 3 to
  bar 11); `acid` 34 Diode Acid on the Filter 1 page (a two-bar F / Db bass figure, legato; F1 Cutoff 379 Hz → 2.99
  kHz from bar 3 to bar 9, Shaper Drive 52 → 90 % from bar 9 to bar 13). The page's tapes read these values in the
  recorded stills; the stage's POS readout shows the played value, Mod 1's sway included, so caption the tape.
- The cut (26 bars): wave 1-3 wide title, 3-5 wide context, 5-10 close, 10-12 detail; fm 8-12 close, 12-14 detail;
  acid 6-10 close, 10-12 detail, 12-15 wide end. Each close shot ends after its value has reached the caption's
  number. Over those bars wave reads -24.6 LUFS, fm -28.7 and acid -31.0: `gainDb` fm +4, acid +4.5.
- The capture badge runs two rows into the content of the plug-in stills (not of the video frames): gallery.json
  `"trim": 2`.
- Automate the raw parameters, not the macros: most macros carry `outputGain` trims, and on the bass
  presets Open and Drive pull the level down 3-4 dB as they rise; the raw lanes hold it within 1 dB. The specs' `state`
  sets each automated parameter to its first breakpoint, so the editor reads the take's start before Play. Wave Pos is
  also swayed by Mod 1 in most pads, so the stage ribbon and the handle move around the automated value.
- Offline: no CLI plays automation (`hl-render` plays fixed phrases), so the work dir's `tools/hl_take` renders a set
  spec through `hl::Engine` (preset, clip, lanes mapped by `hl::fromNormalized`) and `tools/perbar.py` prints per-bar
  level and spectral centroid. Over the same chord, the three takes move the centroid 1.3 → 2.9 kHz (wave), 1.8 → 2.7
  kHz (fm) and 0.54 → 2.2 kHz (acid). FM depth barely shows on bright or low-passed presets (Steel Pendulum, Glacier
  Bells); Zero Chimes shows it best.
- profiles.json: `cloneFrom` Tract Form, `cid` `ABCDEF01-9182FAEB-48626D75-4E747264`, root `Nitride`, `nameAttr`
  `NitridePresetName`, lane offset 1 (no sidechain). State: root attributes `modMatrix` and `macroNames` (JSON) and a
  `NitrideCurves` child with `lane1Curve..lane4Curve`, plus 142 PARAMs (choices as indices). preset2state prints `@name`,
  `@modMatrix`, `@macroNames`, `@lane1Curve..@lane4Curve`; Quality and Touch Play print at their defaults.
- Editor 1280x800 pt (window 1280x819), accent #909afe (OKLCH hue 278), Osc B / Filter 2 cyan #3fd1de, shaper gold
  #fda57e. The stage (prism ribbon, dual-filter spectrum, shaper, stereo bloom) is the same on every page; the deck
  below follows the station strip, whose tabs sit at window y 460, x 74 (Osc A), 180 (Osc B), 285 (Filter 1), 391
  (Filter 2), 496 (Env), 602 (Space), AX titles "Osc A deck" .. "Space deck" (", open" on the current one). The editor
  opens on Osc A every time its window opens. A click on the prism ribbon plays a note (Touch Play) and a drag moves Wave
  Pos and Warp: switch pages only from the station strip.
- Details at (640, 520) take a 1920x1080 crop that cuts the prism card, the spectrum's bottom edge, the description's
  first line, the Filter 1 tab and macro 3: covers `[640, 520, 1920, 50]`, `[640, 520, 520, 316]`, `[640, 844, 36, 78]`,
  `[640, 1095, 90, 60]`, `[640, 1500, 178, 90]`, all `0x09090b`, leave the shaper, the stereo bloom, the page's picture
  and its values whole.

## Torus Glide (PR #106; re-shot on the studio kit 2026-12-02)
- Founder: show the internal generation; MIDI notes that rise inside the manifold sound wrong. The clip is empty
  and DRONE (the stage button; parameter `padHold`, "Drone Hold") is on. Space no longer latches it. Gate it:
  padHold 0 at beat 0 -> 1 at beat 0.02, so the drone starts with the transport and the edit finds bar 1.
  Automate `padX`, `padY` and one macro (`macro2`, a host parameter 0-7; the kit's presets route their macros).
- Takes (172 BPM, 16 bars; `~/.cache/hba-media/work/torus-glide/cfg/gen_sets.py` writes the sets): `spiral` 29 Glass
  Bell Shepard Halo (Spiral world, the editor's default Play page; Climb), `motion` 30 Super Organ Risset Cathedral
  (Mobius, Motion Mod 1 tab; Pull), `matrix` 23 Velvet Choir Space Bloom (Copedent, Motion Matrix tab; Scene).
  The drone tails past 16 bars (19 bars of sound) and its quietest 50 ms is the drone itself (-29 to -33 dB).
- State: root `TorusGlide` with `TorusGlidePresetName`, `modMatrix`, `macroNames` (JSON array), a `TorusGlideMatrix`
  child (`json`, the chord scenes) and a `TorusGlideModCurves` child (`lane1Curve..lane4Curve`); `dropUnknownParams`
  removes the QA set's stale PARAMs (112 remain). Lane offset 1. preset2state prints `@name`, `@matrix`,
  `@lane1Curve..@lane4Curve`, `@modMatrix`, `@macroNames`.
- Editor 1280x800 (window 1280x819) at (1240, 540), title `Torus Glide/<track>`; background 0x09090b, accent hue 198
  (#00c3cb). The stations (Play, Spiral, Chords, Sound, Sub, Shape, Space, Output) sit under the stage at y about
  454; the Motion tabs at y 96: Mod 1 at x 678, Matrix at 1203-1205. Same macOS 27 badge masks as Livecut.
- Detail offsets: (640, 190) the Spiral stage and Bell panel (the maximum x offset is 640, which clips the
  Mobius tab, so start below the tab row), (640, 520) the Motion and Matrix pages.
- The catalog said "Five timbres"; it has seven (flagged, not fixed).

## Strike Body (PR #107; re-shot 2026-12-08 on main cebd13f9, HBA-208, version 1.2.0)
- Strike Body is snares, claps, rims, toms and metals now; kicks are Kick Stencil's, so no take has a kick. The sets use no
  kick at all (the Anvil take puts the Kirchhoff Anvil Hit on the downbeat where a kick would sit).
- One instance per drum voice: each take is three MIDI tracks, each with its own preset (spec `tracks` list), the
  featured one FIRST so its device is the one Live shows. Kit mode keys by pitch class: 36 Main, 37 Ghost, 38 Rim,
  39 Roll. Hat `outputDb` -9, clap -4.5.
- Factory macros are named and routed per preset (rest 0), so the takes automate the featured preset's macros
  (172 BPM, 16 bars; `~/.cache/hba-media/work/strike-body/v2/cfg/gen_sets.py` writes the sets): `snare` Neuro Crack
  185Hz on the Body page, Punch `macro4` (0 -> 1 bars 4-10, held to 13, 0.3 at 16) and Tail `macro7` (0 -> 0.8 bars
  7-11), with Layered Neuro Clap and Razor Neuro Hat behind; `punch` Steel Snap on the Punch page, Smack `macro6` and
  Snap `macro3` (0 -> 0.9 bars 6-9.5), with Warehouse Rim Clap and the hat; `metal` Kirchhoff Anvil Hit on the Shell
  page, Metal `macro5` and Ring `macro3`, with Rectifier Neuro Snare and the hat. Live's lane headers read "Strike
  Body Macro N" (host names), not the macro names.
- Routes: Punch -> punch + pitchDrop; Tail -> tight -0.4; Smack -> smack (Disperser, Scoop, Drive); Snap -> tight
  +0.4; Metal -> metal; Ring -> shellDecay. The Mn tags on the deck readouts are the macro numbers.
- The Modes "root" readout moves with the Metal macro (294-304 Hz in the take): quote it only from the still used.
- Cut (26 bars, 36.3 s): snare wide 1-3 (title), wide 3-5 (context), close 7-11, detail 11-13; punch close 5-9 (both
  macros move here; in bars 1-5 only Smack does), detail 9-11, close 11-13; metal close 5-9, detail 13-15; snare wide
  13-15 (end). Over the used bars snare -18.2, punch -19.4, metal -18.9 LUFS: `gainDb` punch +1.2, metal +0.7.
- State (no version attribute; `setStateInformation` needs only the root tag `StrikeBody`): root attributes
  `StrikeBodyPresetName`, `modMatrix` (every route), `macroNames` (one name per line, `metaLinesAttrs`) and
  `lane1Curve..lane3Curve` (Env 1, Env 2, LFO, on the root, no child), plus the PARAMs. preset2state prints
  `@name`, `@modMatrix`, `@macroNames`, `@lane1Curve..@lane3Curve`. Lane offset 1 (no sidechain bus).
- Editor 1280x800 (window 1280x819) at (1240, 540), title `Strike Body/<track>`; background 0x09090b, accent hue 350
  (#f072b3). Stations along the stage's foot are not AX buttons: raw clicks in the window frame at y 452-457: Play
  124, Body 253, Shell 380, Wire 510, Punch 622-638, Drive 767, Output 895. Motion tabs (E1, E2, LFO, ... Matrix)
  at y 99, Matrix about x 1218.
- Live's browser was open on its Plug-ins list (other makers' names): crops as Tract Form's, video `wide` [1146, 528,
  3894, 2190], gallery `session` [1146, 466, 3894, 2190]. Closing Live's browser before the takes avoids this crop
  (HBA-2X9 and Cutline were shot that way).
- The wide shots' captions then sat over the deck's left column, cut off beside the box. The `snare` take (both wide
  shots) has its own `mask`, which repeats the badge boxes and paints the column out in the video's background:
  `[[2496, 1080, 108, 2, "0x393738"], [2496, 1082, 108, 36, "0x2a2829"], [2480, 2058, 800, 560, "0x0c0b0e"], [2480,
  1968, 380, 82, "0x0c0b0e"]]`.
- Capture badge: in the video at x 2496-2604, y 1080-1117; its colours depend on whether the plug-in window was key:
  snare (inactive) top rows 0x393738, body 0x2a2829; punch and metal 0x474546 / 0x363334. Stills: y 1018-1057,
  snare 0x302e2d, the others 0x3d3b3b (row 1056 0x000000, 1057 0x070708); per-item `mask` on session items. In
  p-*.png the pill reaches two rows into the content: `trim: 2` (full shots 2560x1598).
- Video content background is 0x0c0b0e (stills 0x09090b): use 0x0c0b0e for the video's `bg` and covers, 0x09090b
  for gallery covers.
- Details: snare (640, 0) (top bar, the hit picture's right, "Line them up", stations Shell..Output) with a cover
  [640, 936, 1920, 144] below the stations' divider (content y 934-935). Punch and Shell pages at (640, 520) with
  covers [640, 1040, 60, 60] ("p" of "Disperse · scoop"; Shell: [640, 1112, 60, 30], "here" of the description),
  [640, 1515, 175, 70] (macro slot 3, x 594-799 px, would read "NAP"/"ING"), [2500, 1560, 60, 40] (the window's corner).
- Lower-third captions over the close shots sit on the page title, and translucent cards ghost it: `alpha: 1`. The
  Shell kicker "Shell page · Kirchhoff Anvil Hit" needs `width: 540`.
- Vercel skipped the production deploy after the PR #107 merge; redeploying main fixed it.

## Subprint (PR #108; re-shot 2026-12-08 on main cebd13f9, HBA-208)
- Takes: `reese` Bristol Chest Roller (14) on the Core page, Open `macro1` and Detune `macro6`; `fang` West Fold Iron
  Fang (24) on the Drive page, Fang `macro3` and Grit `macro6` (Mod 5 is an ADSR envelope routed to drive, so the
  transfer curve moves on every note); `strata` Glass Freeze (04) on the Strata page's Grain tab, Freeze mode, held
  notes (F, Ab, Bb, C, G), Vowel `macro1` and Cloud `macro4`. Lane offset 1. The macro bars name the macros; Live's
  lanes read "Subprint Macro 1/6" and "Macro 1/4". The reese and fang cards read "Click PRINT to capture Gen 2" (true:
  those presets print nothing).
  The editor opens on the Strata station with an empty buffer for non-Strata presets: switch page before the take.
- Cut (36.27 s): reese wide 1-3 (title), wide 3-5 (context), close 5-9, detail 9-11; fang close 5-9, detail 9-11;
  strata close 5-9, detail 11-13, close 13-15; reese wide 13-15 (end). Takes within 0.3 dB RMS, no `gainDb`; raw
  -22.3 LUFS, mastered -15.5 LUFS, peak -4.9 dBFS.
- Live's browser was open on its Plug-ins list (other makers' names): crops as Peak Mantle's, video `wide` [1146, 528,
  3894, 2190], gallery `session` [1146, 466, 3894, 2190]. Closing Live's browser before the takes avoids this crop
  (HBA-2X9 and Cutline were shot that way).
- With that crop the title and context captions overlap the plug-in window's left edge by about 80 px, and "alog
  Reese" peeked out beside the box. The `reese` take (both wide shots) has its own `mask`, which repeats the badge
  box and paints the deck's left column out: `[[2490, 1082, 145, 36, "0x363334"], [2484, 2080, 746, 480,
  "0x0c0b0e"]]`.
- Capture badge: the .mov's plug-in title bar is 0x363334 (reese, fang; strata 0x2a2829), pill at x 2495-2600,
  y 1082-1117: video mask [2490, 1082, 145, 36, "0x363334"]. Composite f- stills: pill x 2496-2627, y 1019-1057, its
  last two rows on the editor's black edge: gallery mask [2486, 1018, 154, 38, "0x3d3b3b"] (strata "0x302e2d"),
  plus [2486, 1056, 154, 1, "0x000000"] and [2486, 1057, 154, 1, "0x070708"]. p- stills: `trim: 4` is enough.
- Editor background: 0x0c0b0e in the .mov frames (video `bg` and covers), 0x09090b in the p- stills (gallery).
- Details at (580, 520): x 580 keeps macro 3's label whole and the right-hand values in frame. Covers (content px)
  paint out the page's description and token fragments and the Core station fragment at the left edge:
  [580, 722, 100, 190] and [580, 962, 140, 520] (background colour as above); the same boxes work on the Core, Drive
  and Strata Grain pages.
- Strata's print loads from the state itself: the root attributes `SubprintPrintGen="2"`, `SubprintPrintRoot` (the preset's
  printRoot, 31 for Glass Freeze) and `SubprintPrintBpm="172"` make `setStateInformation` render the Gen 2 print (the
  spec's track-level `attrs`). The card then reads "GEN 2 · G1 · 2b" (Gen Mix 55 %, routing Re-Sculpt) with no preset
  click, so Live's automation stays on.
  Only Gen 2 works this way; a preset with `printStacks` > 0 (08 Strata Neuro Stack) would still need the Next-preset click.
- State: root `Subprint` with `SubprintPresetName`, `modMatrix`, `macroNames` and a `SubprintCurves` child with
  `lane1Curve..lane6Curve` (six Motion modulators). The device is cloned from the QA set's Lineage. preset2state prints
  `@name`, `@autoPrint`, `@printRoot`, `@printStacks`, `@modMatrix`, `@macroNames`, `@lane1Curve..@lane6Curve`.
- Editor 1280x800 (window 1280x819) at (1240, 540); accent OKLCH hue 166 (#4bc599 in captions, computed). Station row
  y about 448 (Strata x 857); Motion tabs at y 96: Mod 1 x 590, Mod 2 x 642, Matrix x 1198. The window may re-centre
  after a few seconds: read its real rect from each take log (it stayed at (1240, 540) in this round).
- Don't claim "16-grain": only the commit title says it. The Freeze plays the print as overlapping grains (Overlap tape).

## Kick Stencil (PR #109; re-shot on the studio kit 2026-12-02) — examples/kick-stencil
- The kicks come from a MIDI clip, not from the sequencer. Since the kit port `seqRun` is a setup parameter
  (`automatable = false`), so Live has no lane for it: a gate automation on it never reaches the plug-in (the Neuro take
  recorded digital silence). Setting `seqRun` 1 in the state is no fix either: with the transport stopped the sequencer
  runs on its own clock, so kicks sound before Play. Keep `seqRun` "0" and `refBassMode` "0" in `state` (neither lives in `KickStencilStateJson` / `bundle`).
- Kit mode (`keyTrack` Kit, the factory default): note 36 + n strikes slot n (A..D), played at the preset's Tune plus
  the slot's own offset (`engine.cpp`, pending triggers), velocity from the note; noteOff does nothing. So the clip uses
  notes 36 (A Main) and 37 (B Ghost), never a pitch of its own. `gen_sets.py` (`dt_notes`) writes the clip from the
  preset's own pattern: only steps before `seqSteps` (16 by default; steps 16-31 are inert), ratchets as sub-hits
  (velocity x 0.82 - 0.08 k), swing delaying odd steps, tiled over 16 bars. 01/06/28 give A on 1 and 2.5, B on 3
  (beats 0, 2, 2.5 of each bar).
- State: `KickStencilRoutesJson`, `KickStencilModCurvesJson` and `KickStencilMacroNamesJson` come from preset2state (`@routes`,
  `@modCurves`, `@macroNames`; profiles.json). Without `KickStencilRoutesJson` the plug-in migrates the session as a Kick Stencil 1.x
  one. `KickStencilStateJson` holds the curves, kit and pattern. Each factory preset has its own eight macros (host parameters
  `macro1`..`macro8`, rest 0): automate those. Lane offset 4. Turn the Reference Sub off (`refBassMode` "0" / "Off").
- Takes: neuro 01 Neuro Core 52 (recorded on the Core page, Sweep tab, the stage's hit picture; Click `macro1`, Boom `macro4`), bitten 06 Asym
  Bitten (Shape page, Shaper tab; Bite `macro5`, Drive `macro6`), birch 28 Birch 22 Studio (Compose page; Click `macro1`,
  Boom `macro4`; the first neuro take, kept in `stills/neuro-old`, was silent from the seqRun gate). Editor 1280x819 at (1240, 540), title `Kick Stencil/Kick Stencil`, accent hue 130; stations at window y about 448
  (Play x 130, Core 269, Impact 410, Shape 549, Master 690, Compose 829; Shape tabs y 514: Balance 83, Shaper 143,
  Box cut 200).

## Prism Vein (PR #110; re-shot on the studio kit 2026-12-02) — examples/prism-vein
- Effect on dry long-note stems: reese (01 Iridescent Nines, Lattice), chords (23 Endless Cloud, Freeze engine) and saw
  fifths (12 Talking Reese, Comb). All three open on the Colour page, which shows the engine's own picture; the
  engine tabs Lattice, Comb, Vocoder and Freeze are on that page. No QA set: the device is cloned from Pole Field
  (profiles.json `cloneFrom`), so a fresh root is written and no stale PARAMs carry over.
- State (v2): root `PrismVein` with `PrismVeinState="2"` (without it the plug-in loads the defaults whole),
  `PrismVeinPresetName`, `chords` (four slots as JSON), `modMatrix`, `macroNames` and a `PrismVeinModCurves` child
  with `lane1Curve..lane4Curve`, plus the PARAMs. preset2state prints `@name`, `@chords`, `@modMatrix`,
  `@macroNames`, `@lane1Curve..@lane4Curve`. Decode a generated set's state before a take.
- Lane offset 4 (the sidechain bus, as before). Macros are host parameters (`macro1`..`macro8`) resting at 0.
  Removed since v1: Source (`inHarmMix`), Focus Q and the global Motion depth. Color is 0 for the dry body and 1
  for the engine alone, level matched: 0.6 with ramps between 0.5 and 0.7 keeps the source up front. `freeze` is a
  toggle that holds any engine's ring (60 s); automate it at beat 31.9 -> 32 to flip it at bar 9.
- Chords: with no MIDI on an audio track the preset's own four slots step every Progression (1 bar, 2 bars...).
  CHECK THE STEMS' CHORDS AGAINST EACH PRESET'S before choosing: the stems play Fm7, Dbmaj7, Eb, C7, Fm9, Db, Bbm, C
  two bars each (roots F Db Eb C F Db Bb C, `scripts/stems/render_stems.cpp`). Iridescent Nines fits. Endless Cloud's
  Ebmaj9 / Bbadd9 / Cm11 / Abmaj7#11 (with D natural) and Talking Reese's one-bar Fm, Fm, Db, Eb did not, so
  the takes use copies of those two presets with chords set to the track's (`endless-cloud-track-chords.json`:
  Fm7, Dbmaj7, Ebsus2, C7 at its own two bars; `talking-reese-track-chords.json`: Fm, Db, Eb, C at two bars),
  passed as `preset` paths. Captions then say "its chords set to the track's", never "factory chords".
- Takes: Lattice (Color, Bright, Swirl), Freeze (Freeze toggle on at bar 9, Bright, Stretch), Comb (Color, Vowel,
  Growl). The Freeze take's ring sounds on after the stem ends (19 bars to cut from, 36 stills).
- Window 1280x819 at (1240, 540), title "Prism Vein/<track name>"; editor background 0x09090b, accent hue 212
  (#5aa9ff in captions). macOS 27 badge masked as for Livecut (video mask 2492,1078,140,40; gallery 2480,1012,160,42,
  `trim: 4`). Close-shot captions (width 480) hide the left text column: the Freeze caption sets `bottom: 400`
  (captions.mjs) so it sits above the Freeze toggle and engine tabs.
- Detail offsets used: (640,0) chord panel and spectrogram, (0,520) engine column with the toggle and held
  partials (the parameters are cut at the right edge), (640,520) comb plots and parameters (a few pixels of the
  description's last line show at the left edge).
- Not shown: Vocoder (the Lattice on the reese, Freeze and Comb were the three takes) and the Motion Matrix page.

## Hitglide — an effect on dry drum stems; no QA set, the device is cloned from Pole Field
- An audio effect (stereo in and out, a disabled sidechain, not a synth): with Source Auto it captures the input's
  latest hit and ratchets it past 30 Hz into a tuned tone that lands on beat 1, so the takes play drum stems.
- Takes (172 BPM, 16 bars, one Hitglide on an audio track; `cfg/gen_sets.py` in the work dir): `break` break + Break
  Fusion on the Trajectory page (Whip `macro2` 0 → 1 over bar 5, `dynamics` 0.66 → 0.25, +32 % → −50 %, over bar 9);
  `drop` hits + Neuro F2 Drop on the Fusion page (`targetNote` stepped F2, G#2, D#2, F2, C#2, D#2, F2, two bars each
  from bar 5, each change half a beat after the barline; normalised (note − 24) / 60); `capture` break + Liquid Rise on
  the Capture page (`captureStart` 0 → 0.4, 0 → 34.6 ms, over bars 5–7; `grainWidth` 0.675 → 0.2, 185 % → 90 %, over
  bars 10–12). Break Fusion ratchets in the second bar of each two-bar cycle; Neuro F2 Drop on beats 3–4 of every bar.
- Trigger Auto Bar also runs on Hitglide's own clock while Live is stopped, so every set gates it: the `trigger` lane is
  Perform (0) at beat 0 and Auto Bar (0.35) from beat 0.02, and the track's `state` sets `trigger` to 0. Before Play
  the editor reads Perform; that is the gate, not a missed lane. Auto Bar keeps firing while Live's transport runs past
  the clip, so every take sounds past bar 16: cut inside bars 1–16.
- Read caption numbers off the recorded frames, not `rc_take`: in Live Break Fusion's header reads 11.5 Hz → A2
  (11.3 Hz before Play), where the offline render printed 9.3 Hz.
- Measure a preset on a stem with the work dir's `tools/rc_take` (`rc::Engine`, a stem, host-parameter lanes as the
  set writes them; prints per-bar level, hit count, source and the played values); `rc-render` plays only its built-in
  phrases. Presets whose fused pitch measured clean and loud on the break: Break Fusion, Neuro F2 Drop, Liquid Rise,
  Peak Sub Lift, Snare To 808. Arc-shaped presets (Lo-Fi Stutter, Velvet Horizon) and the Growl and Metal rebounds
  carry no clean pitch; Bucephalus Ball sits about 10 dB under the break.
- profiles.json: `cloneFrom` Pole Field, `cid` `ABCDEF01-9182FAEB-48626D75-4874676C`, root `Hitglide`, `nameAttr`
  `presetName`, lane offset 4 (the sidechain bus). State: root attributes `modMatrix` and `macroNames` and a
  `HitglideModCurves` child with `lane1Curve..lane4Curve`, plus the PARAMs (`setStateInformation` adds missing ones at
  their defaults). preset2state prints `@name`, `@modMatrix`, `@macroNames`, `@lane1Curve..@lane4Curve`; Fire, Touch
  Play and Mix Lock are session settings and print off. Macros are host parameters `macro1`..`macro8`, resting at 0.
- Editor 1280x800 pt; accent #f8719a (sampled), fusion cyan, apex gold. It opens on the Trajectory page. The six
  stations are AX hotspots titled Trajectory, Capture, Fusion, Filter, Space and Output, at window y ≈ 430 (x ≈ 157,
  350, 543, 737, 930, 1123; 1.1.1 had no Output); the source tabs (M1..AT) and Matrix (x ≈ 1198) sit at y ≈ 97, and the Fusion station also marks the Fus
  tab. FIRE, LATCH, TOUCH, the hit pads and the capture history sound or change the capture: leave them alone in a take.
- Details at (580, 520) show the station row and the deck's picture and values with whole words, once the take's
  `cover` paints out the top graph's foot (`[580, 520, 1920, 180]`), the description's line ends (`[580, 1108, 120,
  66]`) and, on the Trajectory page, the Cycle and Release menus (`[580, 1390, 60, 72]`).
- Capture: plug-in window (1240, 540, 1280, 819); Lumenverb's video `wide`, gallery `session` and badge and Post masks
  fit these frames unchanged.

## HBA-2X9 (re-shot 2026-12-08 on main cebd13f9, HBA-208) — no QA set; the device is cloned from Tract Form
- Chords, a pad and a lead, all polyphonic: `cathedral` 43 Saw Stack Cathedral (the bench on Serial 4, its Filter 1 page; Swarm
  `macro2`, Motion `macro4`) and `choir` 47 Formant Choir Drift (Motion LFO 1; Vowel `macro1`, Drift `macro4`) play Fm9,
  Dbmaj7, Ebadd9 and Cm7, one chord per bar; `horizon` 45 Split Horizon Lead (Motion Matrix; Split `macro2`, Motion
  `macro4`) plays an F minor line. All presets route and name the macros (rest 0). The horizon take is quiet (-36 dB rms):
  `gainDb` +5 lands it within about 1 dB of the others (per-shot RMS -18.8 to -20.2 dB after mastering). HBA-2X9's six site clips come from `vl-render`, not factory/showcase; its demo chord phrase is C minor, so the lines are the set's own.
- profiles.json: `cloneFrom` Tract Form (an instrument), `cid` `ABCDEF01-9182FAEB-48626D75-48327839` (the Audio Module
  Class in `moduleinfo.json`), root `HBA2X9`, `nameAttr` `HBA2X9PresetName`, lane offset 1 (no sidechain bus).
- State: root attributes `HBA2X9PresetName`, `HBA2X9Matrix` ("source,dest,amount;" for 16 slots), `HBA2X9MatrixMaps`
  (each route's response map, may be empty), `HBA2X9MacroNames` (one per line) and a `HBA2X9Curves` child with
  `lane1Curve`/`lane2Curve` (the two LFOs). preset2state prints `@name`, `@matrix`, `@maps`, `@macroNames`, `@lane1Curve`,
  `@lane2Curve`. There is no version attribute.
- Editor 1280x800 (window 1280x819) at (1240, 540), title `HBA-2X9/<track>`; accent #ff5a2a. It opens on the bench with the
  Source page; the Motion tabs are at y 107 in the window frame: LFO 1 x 1114, LFO 2 x 1165, Matrix x 1218. The route
  (Serial 4 / Serial 6 / Parallel / Split) is chosen by the preset.
- Live's browser was closed, so the wide and session shots use the whole arrangement: video `wide` [372, 62, 4748,
  2670] (Live fills video rows 62..2731, black below), gallery `session` [372, 0, 4748, 2670] (the stills sit 62 px
  higher than the video: Live rows 0..2671). No left-column cover was needed.
- Capture badge: video wide mask [2494, 1082, 112, 35] in the title-bar colour (0x2a2829 cathedral, 0x363334
  choir/horizon); in the stills it is purple at x 2496..2627, y 1018..1057: mask [2494, 1018, 136, 38] (0x302e2d
  cathedral, 0x3c3b3b horizon) plus [2494, 1056, 136, 2, "0x000000"]. Full shots: `trim` 4.
- Details at (640, 520) need covers (content px): [640, 835, 30, 55, "0x0a0a0b"] the MIX value, [640, 1090, 60, 120,
  "0x09090b"] left-column text tails, [640, 1520, 172, 60, "0x09090b"] the macro 3 cell, [2410, 524, 62, 20,
  "0x060608"] the PEAK label whose value sits above the crop.
- Close-shot lower captions: `width` 520 (ends at x 584, clear of the deck pictures that start near x 598; at 480,
  "Ladder 12" and the Matrix description peeked out beside the box).

## Resolvent 2.0 (2026-12-11, HBA-287) — effect on dry stems; no QA set, the device is cloned from Pole Field
- One phase-locked partial mover: Glide (Morph moves every partial toward the target's nearest tones), Target (root and
  notes), Stack (each partial also sung at a voicing's tones), Echo (repeats that go back through the mover, Resolve
  settling them into the target), Output (Low Guard, tilt, width, mix, limit). Latency 4195 samples at 48 kHz (87 ms).
  1.x's Corpus, Sculpt, Cascade, Freeze, user audio and banks are gone, and its presets do not load.
- 1280x800 kit editor (window 1280x819), accent #d29a0f (sampled). Stage: the Field (every partial as a thread over the
  last 3 s, target lanes glowing by Morph) with its keyboard, then five stations; station columns are 232 pt from x 60:
  Glide 176, Target 408, Stack 640, Echo 872, Output 1104, clickable at editor y 356-458 (window y 439 used). The editor
  always opens on Glide; the page is not saved.
- Nothing sounds while the transport is stopped, so bar 1 is the first sound and no onset is needed.
- Sets ask for the window at (1114, 610); macOS holds it above the Dock at (1114, 559), so the pointer parked at
  screen (1514, 662) rests at editor (400, 84), blank stage between the summary line (to x 302) and the source
  strip (from x 560). At x 1240 it would sit on the summary line's text.
- profiles.json: root `Resolvent`, `nameAttr` `presetName`, lane offset 4 (sidechain bus), `metaAttrs` `modMatrix` and
  `macroNames` (a JSON array, as the session keeps it), `metaChildAttrs` `lane1Curve..lane4Curve` under the
  `ResolventModCurves` child. preset2state prints `@name`, `@modMatrix`, `@macroNames`, `@lane<N>Curve` and every
  parameter; Root is a choice index (C 0 .. B 11), Notes an index into the note sets (Min9 9, Minor Scale 12), so a set's
  `state` can retarget a preset to the stem's key (F minor) without a new preset file.
- Takes (work dir `resolvent/v2`, TAKES.md there): `glide` chords + Chord Snap (Morph 0 -> 100 % over bars 3-5, Slide
  `macro2`), `echo` stabs + Chord Echo set to F Min9 (Repeats `macro2`, Bounce `macro6`), `stack` lead + Strummed Glass set
  to F Minor Scale (Stack, Strum `macro2`). Click Echo or Stack before Play.
- Pick by measuring the share of tonal energy on the target's pitch classes, the mean cents off 12-TET and the level
  against the dry stem; on stabs measure the gaps between hits, where the echoes are. A preset whose Mod 1 sways Stretch
  or Morph sits 14-22 cents off throughout; Bloom over 100 ms on a fast lead glides voices through off-scale pitches.
- `cn-render` plays a preset over a WAV without automation; for automated candidates write a small renderer on
  `cn::Engine` that sets parameters per block. cn-render treats any bare argument as the output path.

## Lumenverb (2026-12-08) — a reverb on dry stems; no QA set, the device is cloned from Pole Field
- A reverb reads only where the source leaves space: on the break every room preset measured L/R correlation 0.95+
  and the tail sat under the hits. So `build_stems.sh` gained two sparse, room-free stems: `hits` (mono snare on beat 3
  and rim on beat 1 of every bar) and `stabs` (one-beat chord stabs on beat 1 of every bar, the chords stem's chords,
  cutoff 1.5 kHz so an octave shimmer above them is new). The other stems carry the showcase synths' small room.
- Takes (172 BPM, 16 bars, one Lumenverb on an audio track; `cfg/gen_sets.py` in the work dir): `inhale` hits + Half-Bar
  Inhale (velvet window synced to 1/2; `shape` -70 % for bars 1-4, 0 by bar 9, +100 % by bar 12) on the Envelope page;
  `hall` the mono lead + Breathing Vault (Cathedral; Tail `macro5`, Darken `macro1`) on the Space page's Decay EQ view;
  `halo` stabs + Nonlinear Cathedral (+12 st; `shimmer` 10 % -> 100 % over bars 2-7, `freeze` on at beat 33, off at 48)
  on the Shimmer page. Offline the Shape lane turns the snare's tail from -22 -> -49 dB (decaying) into -31 -> -25 dB
  (rising into the downbeat); Freeze holds the tail at about -31 dB where it would fall to -45; the lead comes out at
  L/R correlation 0.39. Choose shimmer intervals against the freeze: Oct+5th adds D over the Db chord that follows.
- Measure presets on a stem with the work dir's `tools/ap_take` (ap::Engine, a stem, host-parameter lanes as the set
  writes them); `ap-render` plays only its own test signals. Octave shimmer on bright saws barely moves the spectrum
  (their harmonics already hold the octaves); a sine stab showed it (880 Hz +27 dB at Shimmer 100 %).
- profiles.json: `cloneFrom` Pole Field, `cid` `ABCDEF01-9182FAEB-48626D75-4C6D6E76`, root `Lumenverb`, `nameAttr`
  `presetName`, lane offset 4 (a disabled sidechain input). State: root attributes `modMatrix` and `macroNames` (JSON
  array) and an `LumenverbModCurves` child with `lane1Curve..lane4Curve`; preset2state prints `@name`, `@modMatrix`,
  `@macroNames`, `@lane1Curve..@lane4Curve`. Choices are indices (`dvnBeats` 6 = 1/2), toggles 0/1. Mix Lock is a
  session setting presets never carry.
- Editor 1280x800 pt; accent #1db5e2 (OKLCH hue 225, sampled), FDN teal hue 188, shimmer violet hue 282. The stage's
  five stations (Envelope, Space, Shimmer, Tone, Output) open the deck pages; the Space page has a Lines / Decay EQ
  switch, the Output page holds "Lock Mix (Send mode)". The stage labels Shape as Decay (< -25 %), Plate or Suction
  (> +25 %).
- On load Live shows the set's automation as overridden, as for Diptych: AX-press "Re-Enable Automation" (element
  [25] of Live's main window) before every take and check the editor snaps to the lanes' first values. Missed, a take
  plays only the preset: the editor sits at the preset's values (Half-Bar Inhale's Shape +78 %, macros 0) and the take
  matches a render without the lanes. Check each take against the offline render (the work dir's `tools/perbar.py`:
  per-bar side level and side centroid) by the shape of the change across bars.
- Capture: plug-in window (1240, 540, 1280, 819) in every take; video `wide` [1136, 481, 3984, 2241] and gallery
  `session` [1136, 419, 3984, 2241] keep the whole editor and the lanes and leave out Live's browser (its sample names
  carry a brand and an artist). Masks: the badge (video [2494, 1080, 136, 38, "0x2a2829"], gallery [2494, 1018, 136,
  40, "0x302e2d"]; its last row is y 1057) and the return tracks' "Post" buttons and meter right of the editor (video
  [5040, 2096, 63, 128, "0x313131"], gallery [5040, 2036, 63, 128, "0x363636"]; the editor ends at x 5039).
- No 1:1 detail of this editor is clean on every edge: a 1920-wide crop of the 2560-wide editor always cuts the
  Chamber panel or the envelope graph. Details that cut no word where a whole one fits: inhale (0, 10) (the bottom
  edge sits between the "Suction" heading, rows to 1084, and the Darkness label, from 1091), gallery 06 (601, 478)
  (the macro bar starts at item 3, DOPPLER whole at the top), halo (640, 0). The hall curve tilts only once Darken
  has risen, so the video shows hall as one close shot over bars 7-14 (Tail, then Darken in the macro bar) and the
  gallery takes hall at `at` 0.89. The Decay EQ plot tops out at 24 s while the RT60 runs to 30 s: a curve above
  the 24 s line is longer than 24 s, not 24 s.

## Sendust — a tape echo on dry stems; no QA set, the device is cloned from Pole Field
- An echo shows only where the source leaves room, and its tail outlasts the source. Every take plays a stock stem
  silenced from bar 15 with an 80 ms fade (the work dir's `tools/trim_stems.py`, `stems/to14/stem-*-to14.wav`), so bars
  15-16 are the repeats alone and a cut can end on the tail decaying rather than mid-repeat.
- 2.0 takes (172 BPM, 16 bars; `v2/cfg/gen_sets.py`), one per 2.0 view: `stage` the lead + Motor Dive Echo on the
  Tape page, the stage's pads automated (Throw `dubThrow` on over bars 3-4 and 11-12, Tape Brake `brake` for the first
  two beats of bars 7 and 13; a pad lane is a step, `[a - 0.02, 0], [a, 1]`); `loop` hits + Spring Dub Chamber on the
  Dub Loop page (Feedback 66 % to 108 % over bars 5-8, `feedback` normalised value / 1.15; Dub Cutoff 2.2 kHz to 1 kHz
  over bars 10-11); `space` stabs + Reverse Spring Swell on the Space page (Spring 50 % to 100 %, Spring Decay 4 s to
  7 s, normalised 0.7889 to 0.9593). The 1.0 takes (`dub`, `heads`, `tape`) are in the work dir's root.
- Measure on a stem with the work dir's `tools/rm_set_render` (rm::Engine playing a set spec's track: preset, routes,
  Motion curves, the lanes as Live plays them, latency off; per bar peak, RMS, side, the energy tank's gain, the
  spring's return, motor speed, echo pitch) and `tools/probe.py` (the same spec wet-only, so it prints the echo against
  the dry stem). Offline: Throw raises Motor Dive Echo's echo about 4 dB; Brake takes the motor to 16 % and the
  echoes to -31.7 st and it is back at 94 % a bar later; Spring Dub Chamber's echo goes from 5 dB under the hits to
  2.4 dB over at Feedback 108 % with the tank's gain at 1.00 throughout (2.0's Feedback is the loop's strongest mode,
  so the tank does not act there: don't caption it as acting). Pitch-shifted presets (Fifth Ladder, Abyss Fall) and
  Kronecker routing barely bloom past 100 %; Single routing blooms most.
- profiles.json: `cloneFrom` Pole Field, `cid` `ABCDEF01-9182FAEB-48626D75-536E6474`, root `Sendust`, `nameAttr`
  `presetName`, lane offset 4 (a disabled sidechain input). State: root attributes `modMatrix`, `macroNames` (JSON)
  and `hostProgram` (the preset's 0-based line in `presets/programs.txt`; without it Live puts the device on program 0
  and then sees the change, and every automated parameter shows as overridden), and a `SendustModCurves` child with
  `lane1Curve..lane4Curve`; preset2state prints `@name`, `@hostProgram`, `@modMatrix`, `@macroNames`,
  `@lane1Curve..@lane4Curve`. Choices are indices, toggles 0/1; `setStateInformation` adds missing PARAMs at their
  defaults. Mix Lock is a session setting presets never carry. A preset's display name can differ from its file
  (`polyrhythmic-triplets.json` is "Triplet Polyrhythm"). The work dir's `tools/rm-state-tool check <state.bin>
  <preset.json>` feeds a set's decoded ProcessorState (`tools/extract_state.py`) to Sendust's own
  `setStateInformation` and compares program, parameters, routes, macro names and curves.
- Editor 1280x800 pt, title `Sendust/<track>`; background 0x09090b, accent #e28f15 (OKLCH hue 68, sampled). It opens
  on the Tape station every time the window opens. The stage (Echo Field with its BLOOM band from the lowest Feedback
  the dub loop can grow at, 74 % with Spring Dub Chamber's 30 % Resonance; the tape loop; the five pads THROW, BRAKE,
  FREEZE, REVERSE, KICK) is always above the deck. The six stations are kit hotspots, not AX buttons: click their
  labels at window y 440 (editor y 421), x 157 Tape, 350 Heads, 543 Dub Loop, 737 Space, 930 Tone, 1123 Output.
  `rm-ui-snapshot --script` with `click 543 421`, `tick 30`, `expect focus 2` previews a page without Live.
- The Dub Loop page's TANK bar is the tank's gain (full at 1.0) and turns from teal to orange whenever Feedback times
  the dub filter's peak gain is above 0.99 (from 74 % on Spring Dub Chamber), whether or not the tank acts. The Space
  page draws the spring's decay on a 0-8 s axis with a Spring Decay handle, and its RETURN bar follows the spring's
  level.
- Details (2.0 takes, HBA-289): the Dub Loop and Space pages at content px (640, 520), the stage at (560, 2). Covers,
  all in the editor background (0x0c0b0e in the video, 0x09090b in the stills): Dub Loop `[640, 520, 1920, 412]` (the
  stage's foot and the station row), `[640, 1114, 16, 26]` (the description's tail) and `[640, 1520, 176, 62]`
  (macro 3); Space `[640, 520, 1920, 195]`, `[640, 718, 196, 92]`, `[640, 845, 196, 60]`, `[640, 1114, 56, 26]` and
  macro 3; the stage `[560, 148, 216, 32]` and `[560, 214, 52, 24]` (the summary line's and the Echo Field title's cut
  heads) and `[560, 942, 1920, 140]` (the deck below the stations). Content px start below the 38-row title bar.
- Window: asked for at (1240, 610), macOS opens it at (1240, 559) above the Dock; the parked pointer at screen
  (1514, 662) then rests at editor (274, 84), on the stage's summary line, which has no hover state (`hover 274 84`
  in `rm-ui-snapshot` shows no tip on the Tape, Dub Loop and Space pages). The video's wide box is
  `[250, 60, 4800, 2700]` and the gallery's session box `[250, 0, 4800, 2700]`, with Live's browser closed. Masks:
  video `[2492, 1118, 114, 38, 0x2a2829]` (the capture badge) and `[4352, 182, 750, 92, 0x303030]` (the Pack Overview
  panel's header and text); gallery `[2494, 1058, 138, 38, 0x2f2e2d]` plus `[2494, 1096, 138, 2, 0x000000]` (the
  badge overflows two rows below the title bar) and `[4352, 122, 750, 92, 0x363636]`.
- Retake (HBA-291, `v3`, the bloom band from #444): `at` indexes a take's stills, and both their count and bar 1 move
  between takes (bar 1 fell 1.2 s earlier in the loop take, 0.8 s later in the space take and 0.3 s earlier in the
  stage take than in `v2`), so the same `at` showed a different bar. Pick each shot by bar, read off Live's position
  display in the `f-` still of the same time or by matching the still to the take's video: a still's name is when its
  capture began, and the picture lands up to a second later. The brake is lit for two beats (bar 7 beats 1-2 and
  bar 13 beats 1-2 in the stage take); 07 lands on bar 7's. Live's Info View text at the wide box's left edge is
  masked: gallery `[250, 2262, 208, 56, 0x363636]`, video `[250, 2322, 208, 56, 0x303030]`.
- In a recording the editor shows a ramp's value up to a frame or two late, so start and end captioned shots half a
  bar clear of a ramp, and cut between takes on beat 3 so the bar phase carries across.
- Site clips: `factory/showcase/clips_sendust.cpp` (2.0 presets, each source stopping a bar or two before the end so
  the repeats ring out). On a continuous break the presets' Duck keeps the echo 13-15 dB under the source above
  250 Hz, so a drum clip needs room: drop the break out after a throw (`withDropouts`), or use stabs.

## HBA-G96 — a granular instrument; no QA set, the device is cloned from Tract Form
- No sample to load: every factory preset plays one of six built-in soundscapes, chosen by the `source` choice
  (0 Glass Choir .. 5 Rain & Foley), which the engine synthesises and tessellates in `prepare()`. A dropped file rides
  in the session as `HBAG96SamplePcm` (base64 16-bit PCM), `HBAG96SampleName` and `HBAG96SampleRate`; no factory
  preset uses one, so the sets carry none.
- Takes (172 BPM, 16 bars, one HBA-G96 on a MIDI track, two macros automated; `cfg/gen_sets.py` in the work dir):
  `choir` 01 Glacial Choir on the Terrain page playing Fm9, Dbmaj7, Ebadd9, Cm7 two bars each (Formant `macro1` to 0.6,
  the canvas footer's X reads 62 % at bar 3 and 87 % at bar 7; Air `macro2`, cursor Y and cutoff); `loom` 14 Micro
  Crystal Loom on the Grain page, an eighth-note arpeggio of the same chords (Micro `macro1`: the C2 window's overlap
  6.4x at bar 3 to 7.8x at bar 7; its ms also sways with Orbit Y, so caption the overlap; Prism `macro4`, shimmer, which
  the Grain page shows only as the tape's modulation ring); `roller` 13 Fracture
  Roller on the Filter page, Tract Form's roller line an octave up (Snarl `macro2`, resonance and warmth: the Sculpt
  footer's WARM reads 61 % at bar 4 and 95 % at bar 8, while the deck's tapes keep showing the 42 % and 52 % they rest
  at; Terrain `macro3` to 0.5). Macros are host parameters `macro1`..`macro8`, resting at 0. Nothing sounds while Live is stopped,
  so no gate.
- The Reese Morph terrain is dark: at F1 a reese preset has almost nothing above 300 Hz, so bass lines sit at F2. Many
  presets' cutoff macros barely change the measured spectrum (the Bite and Filter macros of 11 and 20), because the
  cells under the cursor carry little top. Macros that move the cursor or the resonance and warmth are the audible
  ones; measure before choosing (the work dir's `tools/ts_take` plays a set's clip and lanes through `ts::Engine` and
  prints per-bar telemetry; `tools/ab.py` renders static A/Bs; `tools/perbar.py` the per-bar spectrum).
- profiles.json: `cloneFrom` Tract Form, `cid` `ABCDEF01-9182FAEB-48626D75-48673936`, root `HBAG96`, `nameAttr`
  `HBAG96PresetName`, lane offset 1 (no sidechain bus). State: root attributes `modMatrix` and `macroNames` (JSON
  array) and a `HBAG96Curves` child with `lane1Curve..lane4Curve`; preset2state prints `@name`, `@modMatrix`,
  `@macroNames`, `@lane1Curve..@lane4Curve`. Choices are indices, toggles 0/1. Quality and Touch Play are session
  settings presets never carry (Touch Play on: a click on the terrain plays a note).
- Editor 1280x800 pt (window 1280x819), title `HBA-G96/<track>`; background 0x09090b, accent OKLCH hue 180. It opens on
  the Terrain page. The stations under the stage are raw clicks (no AX node) at window y 460: Terrain 86, Grain 215,
  Filter 344, Envelopes 473, Halo 602; the source strip at window y 461: M1 832, M2 868, M3 905, M4 942, Matrix 1234.
  The stage and deck show hover tips: keep the pointer off the editor during a take.
- `ts-ui-snapshot <png> <preset.json> <focus> <tab> --play --display-scale 2` (in the dev build's `ui/`) draws any page
  offline at 2560x1600: focus 0 Terrain .. 4 Halo, 5 Motion (tab 0-3 Mod 1-4, 4 Matrix). Use it to plan crops before recording.
- No 1:1 detail is clean on every edge: the deck's left text column reaches x ≈ 660 px and the value tapes start at
  x ≈ 1848, so a 1920-wide crop cuts one of them. Details sit at (640, 440) with covers over what the left edge cuts:
  FILTER's tail `[640, 858, 22, 24]` and the description's `[640, 1117, 26, 28]`; on the Filter page the selected
  station plate instead, `[640, 846, 176, 78]`. The cursor's note labels cross the top edge at y 440 whenever the
  cluster sits near the middle of the terrain: the choir detail is cut from bars 13-15 (Air has raised it out of
  frame) and the loom one, whose orbit crosses y 440 every bar, from (640, 520), which takes in the macro bar and
  covers slot 3's cut name with `[640, 1520, 165, 75]`; gallery details are single stills, so pick one whose top rows
  are clear (`tools/topedge.py` in the work dir counts label pixels there per frame). Cover colours: 0x0c0b0e in `video.json` (the mov decodes the editor's
  black as that), 0x09090b in `gallery.json`.
- Crops (plug-in window at (1240, 540), Live's browser open) are Peak Mantle's: video `wide` [1146, 528, 3894, 2190],
  gallery `session` [1146, 466, 3894, 2190]. Badge masks differ by take because the active window's title bar is
  lighter, so they sit in `takes.<n>.mask` (video) and each session item's `mask` (gallery): video choir
  [[2498, 1080, 106, 2, "0x373536"], [2492, 1082, 112, 36, "0x2b2929"]], roller the same boxes in 0x454344 and
  0x323133; gallery [[2494, 1018, 136, 38, tb], [2494, 1056, 136, 1, "0x000000"], [2494, 1057, 136, 1, "0x070708"]]
  with tb 0x302e2d (choir) or 0x3d3b3b (roller).

## Vitrelith — a physical-modeling instrument; no QA set, the device is cloned from Tract Form
- Captured 2026-12-11 (HBA-286, version 1.0.0) with the plug-in window at (1240, 559), Live's browser closed. Takes (172 BPM, 16 bars, one MIDI clip each; `cfg/gen_sets.py` in the work dir, `TAKES.md` beside it):
  `vpm` 29 Glossy VPM Clav on the Exciter page (two-step chord stabs; VPM Index 15 → 85 % from bar 3 to bar 9, VPM
  Fold 30 → 75 % from bar 9 to bar 12); `strings` 08 Steel Tension Arp on the Resonator page (eighth-note arpeggio;
  Dispersion 30 → 90 % from bar 7 to bar 11, Waveguide Damp 15 → 50 % from bar 11 to bar 14); `formant` 41 Breath
  Formant Choir on the Body·Form page (Fm9, Dbmaj7/F, Ebadd9, Cm7/Eb held two bars each; Formant Vowel 10 → 62 % from
  bar 5 to bar 9, Formant Shift 0 → -5 st from bar 10 to bar 12). Nothing sounds while Live is stopped, so no gate.
- What measures as audible: VPM Index on the Clav (centroid 0.65 → 1.6 kHz at -1.3 dB); Dispersion only above about 60 %
  (fine-spectrum change 1.2 dB at 62 %, 3.4 dB at 90 %, level flat); Formant Vowel on the Choir (7-10 dB of spectral
  change within 1.4 dB of level). Formant Shift, Skirt and Mix each cost 3-5 dB of level at their extremes, and the
  sequence presets (58-73) measured dark and barely answered VPM. The work dir's `tools/vt_take` plays a set spec
  through `vt::Engine`; `tools/measure.py` and `tools/ab.py` give per-bar and A/B numbers.
- profiles.json: `cloneFrom` Tract Form, `cid` `ABCDEF01-9182FAEB-48626D75-5674726C`, root `Vitrelith`, `nameAttr`
  `VitrelithPresetName`, lane offset 1. State: root attributes `modMatrix` and `macroNames`, a `VitrelithCurves` child
  (the Motion lanes) and a `VitrelithFreeCurves` child (the Free EG lanes), both with `lane1Curve..lane4Curve`, plus 147
  PARAMs (choices as indices). preset2state prints the Free EG lanes as `@free1Curve..@free4Curve`, which profiles.json
  maps back to `lane<n>Curve` under `VitrelithFreeCurves`. Quality and Touch Play print at their defaults.
- Editor 1280x800 pt (window 1280x819), background 0x09090b, accent OKLCH hue 334 (cerise #ef92dd for exciter and
  waveguide), teal 192 (#41d3ce, body and formant), amber 52 (#ffa56c, Morph and Free EG). It opens on the Exciter
  page every time its window opens. The station strip's tabs are hotspots ("Exciter deck" .. "Morph & Gestures
  deck") at window y 460: Exciter 73, Resonator 174, Body·Form 276, Space 377, Voicing 478, Morph·EG 580. A press on
  the chamber switches to Exciter and drags Strike Pos: change pages only from the strip.
- `vt-ui-snapshot <png> <preset.json> <focus> <tab> --play --display-scale 2` (dev build's `ui/`) draws any page at
  2560x1600: focus 0 Exciter, 1 Resonator, 2 Body·Form, 3 Space, 4 Voicing, 5 Morph·EG, 6 Motion (tab 0-3 Mod 1-4,
  4 Matrix, 5 Responses), 7 Library.
- Details at (640, 520) with covers measured on all three pages: `[640, 520, 1920, 30]` (the formant card's
  bottom), `[640, 520, 552, 312]` (the chamber card), `[640, 846, 10, 72]` (the Body·Form plate's edge), `[640, 1110,
  30, 32]` (the description's first line) and `[640, 1500, 170, 92]` (macro slot 3). After them only the two
  full-width rules cross the left edge; with the window at y 559 its rounded corner and 2-px border also reach the
  crop's right and bottom edges: `[2516, 1556, 44, 44]`, `[2558, 520, 2, 1080]` and `[640, 1598, 1920, 2]`.
- Crops: video `wide` [240, 60, 4800, 2700] and gallery `session` [240, 0, 4800, 2700] (the f- composites sit 60 px
  higher than the mov); both end at the editor's right edge and take in the whole arrangement. The capture badge is
  the same in all three takes: video [[2500, 1118, 102, 2, "0x383637"], [2494, 1120, 108, 36, "0x2a2829"]], gallery
  [[2494, 1058, 136, 38, "0x2f2e2d"], [2494, 1096, 136, 1, "0x000000"], [2494, 1097, 136, 1, "0x070708"]], gallery
  trim 2. Live's Pack Overview panel at the right edge: video [4352, 182, 752, 80, "0x303030"], gallery [4352, 122, 751,
  80, "0x363636"]. Once Live scrolls the arrangement (the formant take by bar 12), the clip header's left edge shows
  the tail of the clip name: video `takes.formant.mask` adds [240, 306, 100, 22, "0x4bb3a4"], gallery [240, 246, 100,
  22, "0x56bcaf"].
- The Breath exciter fades in: the formant take's first sample is 33 ms before check_takes' -45 dB onset, so its
  `onset` is set by hand (2.1625 s). The Choir's Mod 1, a four-bar sine at 0.48, also moves Formant Vowel, so the drawn
  peaks are not where the Vowel tape points: caption the automation, not a vowel. The Body·Form graph draws the
  formant skirt, the filter and their sum; Glass Plate is only its caption. Close-shot captions cover the page title:
  `alpha` 1. The Clav is a 20 dB crest-factor take: at `gainDb` -1.5 (Choir -1.5, Arp 0) its stabs see at most 2.5 dB
  of limiting and it plays at -21.3 LUFS against the others' -14; every dB nearer costs about a dB more on each stab.

## Kymogram — a sampler instrument; no QA set, the device is cloned from Tract Form
- No sample to load. Every factory preset plays one of 24 built-in sources, chosen by the `source` choice: 12
  64-frame scan tables and 12 samples, which the engine builds itself. Only a player's own sample rides in the session,
  as a `UserSample` child, and no factory preset uses one.
- Takes (172 BPM, 16 bars, one MIDI clip each, the raw parameters automated). The specs and `gen_sets.py` are in the
  work dir's `v1/cfg/`.
  - `scan`: 26 Crystal Field on the Source page, playing Fm9, Dbmaj7, Ebadd9 and Cm7 for two bars each. Start goes
    5 → 75 % from bar 3 to bar 9, and LFO 1 sways it.
  - `zplane`: 03 Steel Snarl on the Filter page, a two-bar F minor bass at F1. Morph goes 0 → 100 % from bar 3 to
    bar 9, and Frequency 45 → 75 % from bar 9 to bar 13.
  - `converter`: 10 Twelve Bit Rollers on the Converter page, the Jungle Break's 16 slices from C4 as eighths. Clock
    goes 26.0 → 6.0 kHz from bar 3 to bar 9, and Bits 12 → 8 from bar 9 to bar 12.

  No gate is needed: nothing sounds while Live is stopped.
- Picking presets by measurement (the work dir's `tools/vn_take` plays a set's clip and lanes through `vn::Engine`;
  `tools/perbar.py` prints the spectrum per bar):
  - The converter's clock and bits change a loud break less than the filter changes a bass. Twelve Bit Rollers
    (Hold, Raw) keeps its grit as the clock falls: the share of energy above 3 kHz goes 2.9 → 0.7 %. Jungle Rinse's
    Butterworth output filter moves the spectrum further, but it only dulls.
  - Start above 75 % costs Crystal Field 2-4 dB.
  - Morph on Halftime Vowel raises the level; Liquid LP-HP (Dark Writhe) loses 7 dB.
- profiles.json: `cloneFrom` Tract Form, `cid` `ABCDEF01-9182FAEB-48626D75-4B796D67`, root `Kymogram`, `nameAttr`
  `KymogramPresetName`, lane offset 1 (no sidechain bus).
  - State: root attributes `modMatrix` and `macroNames` (JSON), a `KymogramCurves` child with
    `lane1Curve..lane6Curve` (LFO 1-4, Func 1-2), and 165 PARAMs. Choices are indices.
  - preset2state prints `@name`, `@modMatrix`, `@macroNames` and `@lane1Curve..@lane6Curve`. Quality and Touch Play
    print at their defaults. Touch Play defaults to on, so a press on the caliper plays a note.
- Editor 1280x800 pt (window 1280x819), title `Kymogram/<track>`. Background 0x09090b; accent #40a9ff (OKLCH hue
  250); converter VFD cyan #50ddd5 (hue 190); drive amber #fca953 (hue 64). It opens on the Source page.
  - The stage (caliper, z-plane pole map and response, converter staircase, voices) is the same on every page.
  - The stations are at window y 460: Source 65, Time 151, Converter 238, Filter 324, Envelopes 410, Space 497,
    Voicing 583. The source strip's Matrix tab is at (1236, 459).
  - The caliper is playable (a press plays a note; a drag moves the loop window or the clock), so click only the
    station tabs.
- `vn-ui-snapshot <png> <preset.json> <focus> <tab> --play --display-scale 2` (in the dev build's `ui/`) draws any page
  offline at 2560x1600. Focus 0 Source .. 6 Voicing, 7 Motion (tab 0-5 lanes, 6 Matrix, 7 Responses).
- Details. A 1920-wide crop cuts the caliper card's buttons and the selected station at x 640. Cover these:
  - caliper buttons `[640, 750, 32, 60]` (in card colour)
  - the station `[640, 845, 100, 80]`
  - on the Converter page, the deck title's tail `[640, 1030, 70, 110]` and macro 3 `[640, 1500, 175, 100]`
  - on the Filter page, the row under the tapes `[1840, 1180, 720, 30]`

  The caliper detail at (0, 112) covers four things: the converter header's tail `[1886, 596, 34, 28]`, the source
  strip's F2 `[1876, 860, 44, 44]`, the START tape `[1830, 960, 90, 232]` and the cut source row
  `[100, 1170, 440, 22]`.
