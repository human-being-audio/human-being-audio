# Per-product notes

What was captured, what worked, and what to watch for. Window sizes are the plug-in window including its 19-pt
title bar; positions are where the sets put it (right half of a 2560x1440 display).

## Livecut Redux (PR #100, re-cut #103; re-shot on the studio kit 2026-12-02)
- Effect on an audio track playing the license-clean break (`stem-break.wav`, an Amen-style break from the showcase
  StudioDrumKit). It cuts only while the transport plays, so no gate. No sidechain bus: lane offset 1. The Pad and
  Classic surfaces are gone (PR #146); the editor is the kit's stage over deck pages.
- preset2state exists (`scripts/preset2state/livecut-redux.cpp`): `@name`, `@modMatrix`, `@macroNames`,
  `@lane1Curve`/`@lane2Curve` (the two Motion modulators), then every parameter. State needs the root attribute
  `livecutState="3"` (profiles.json sets it; without it the plug-in loads defaults) plus `presetName`, `modMatrix`,
  `macroNames` and a `LivecutModCurves` child; `dropUnknownParams` strips the QA set's old PARAMs.
- Macros are host parameters 0-7 (`macro1`..`macro8`) and rest at 0 in every preset, so the set automates them.
  Takes: Amen 172 Chopper (Chop, Repeat) on the Cut page; WarpCut Drill (Slices, Warp) on the Shape page; Rush Drop,
  a Perform preset (Push, Grit), on the Matrix page. The Cut page's tab follows the preset's procedure.
- Kit editor 1280x800 (window 1280x819) at (1240, 540), title "Livecut Redux/Break"; background 0x09090b, accent
  #f97b43. The deck stations (Phrase, Cut, Shape, Glitch, Impact, Texture, Resonance, Output) are AX buttons; the
  Motion tabs are not: Matrix is at (1197, 97) in the window frame (title bar included).
- Levels differ by take: amen needed gainDb +2, warpcut -0.5 in the cut. Live's browser was left open, so the wide
  shots show it; the macOS 27 capture badge is masked as for Pole Field (video mask y 1078, gallery y 1012 h 42,
  and `trim: 4` rows off the full views).
- Details at offset (640, 520) cut a stray fragment of the left text column at their left edge (2560 - 1920 is the
  largest offset).
- Close-shot captions (width 480) cover the editor's left text column; make_gallery/captions accept `trim` and
  `width`.

## Tract Form (PR #101)
- MIDI bass line on one track over a drum stem on an audio track. Lane offset 1.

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

## Cutline (PR #105; re-shot on the studio kit 2026-12-01) — examples/cutline
- MIDI track; its audition kit (drums) and 8-voice stab synth (MIDI Slicer) make the sound. Takes: Rollers on the
  Groove page with Build (Macro 3, which opens Motion 1's eight-bar ramp onto Density) and Scene automated; Amen on
  the Play page with padTouch/padProgram/padX/padY; Slicer: UKG Chord Stabs on the Slicer page over a clip of held
  Fm(add9) and D♭maj7 chords, with slicerStyle and gateLen automated.
- Kit editor 1280x800 (window 1280x819) at (1240, 540); background 0x09090b, accent #7ea2f4. Its state needs
  `format="3"` plus `modMatrix`, `macroNames` and `lane1Curve`/`lane2Curve` (profiles.json writes them); without
  the format it loads the default state.
- It opens on the Groove page. The pages along the stage's foot aren't in the AX tree: one `app_screenshot` of the
  plug-in window, then a raw `app_click` at y 452 (window frame, title bar included): Groove 130, Fill 270,
  Lanes 410, Play 550, Slicer 690, Output 830.
- Automate choice parameters at the middle of each value's band: index/(count-1) can land one value low
  (padProgram 0.2 played Repeat, not Roll; scene 1/3 happened to work). Mid-band values: padProgram Repeat 0,
  Roll .22, Density .42, Rate .62, Drop .81, Fill 1; slicerStyle Stab Chop 0, Strum / Flam .3, Break Arp .55.
- The Play page's Repeat program draws its "1/8" and "SHORT" labels on top of each other: keep Repeat off screen.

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

## Strike Body (PR #107; re-shot on the studio kit 2026-12-02)
- Strike Body is snares, claps, rims, toms and metals now; kicks are Datum's, so no take has a kick. The sets use no
  kick at all (the Anvil take puts the Kirchhoff Anvil Hit on the downbeat where a kick would sit).
- One instance per drum voice: each take is three MIDI tracks, each with its own preset (spec `tracks` list), the
  featured one FIRST so its device is the one Live shows. Kit mode keys by pitch class: 36 Main, 37 Ghost, 38 Rim,
  39 Roll. Takes (172 BPM, 16 bars; `~/.cache/hba-media/work/strike-body/cfg/gen_sets.py` writes the sets):
  `snare` Neuro Crack 185Hz (Body page, the editor's default; Metal and Smack automated, with Layered Neuro Clap
  and Razor Neuro Hat behind), `punch` Mefjus Steel Snap (Punch page; Punch and Tight), `metal` Kirchhoff Anvil
  Hit (Shell page; Metal and Smack, with Rectifier Neuro Snare and the hat). Hat `outputDb` -9, clap -4.5.
- Factory macros are unrouted ("Macro 1" to "Macro 8", all 0), so the sets automate the performance parameters
  Punch, Tight, Metal and Smack (host parameters 8-11, normalised; Tight is -1..1, so 0.5 is rest). Do not caption
  macros and keep the macro bar out of details.
- State (no version attribute; `setStateInformation` needs only the root tag `StrikeBody`): root attributes
  `StrikeBodyPresetName`, `modMatrix` (every route), `macroNames` (one name per line, `metaLinesAttrs`) and
  `lane1Curve..lane3Curve` (Env 1, Env 2, LFO, on the root, no child), plus the PARAMs. preset2state prints
  `@name`, `@modMatrix`, `@macroNames`, `@lane1Curve..@lane3Curve`. Lane offset 1 (no sidechain bus).
- Editor 1280x800 (window 1280x819) at (1240, 540), title `Strike Body/<track>`; background 0x09090b, accent hue 350
  (#f072b3). Stations along the stage's foot are not AX buttons: raw clicks in the window frame at y 452-457: Play
  124, Body 253, Shell 380, Wire 510, Punch 622-638, Drive 767, Output 895. Motion tabs (E1, E2, LFO, ... Matrix)
  at y 99, Matrix about x 1218.
- Details used: (640, 0) the "Line them up" lanes, (640, 520) the Punch and Shell pages (a few pixels of the page
  description show at the left edge). Same macOS 27 badge masks as Livecut (video 2492,1078,140,40; gallery
  2480,1012,160,42, `trim: 4`). Live's browser was left open in the session shots; the plug-in window covers the
  second automation lane there.
- Vercel skipped the production deploy after the PR #107 merge; redeploying main fixed it.

## Lineage (PR #108)
- MIDI roller bass line for the Reese and Neuro takes, held notes for the Strata take.
- Strata's auto-print needs the plug-in's own preset load: inject a neighbouring preset, then AX-click
  "Next preset" in the plug-in window. That load disables Live's automation for the track; re-enable it with Live's
  "Re-Enable Automation" button (AX, in the main window).
- The editor re-centres itself and activates Live ~3 s after opening; read the window position from each take log.
- The MP4 went over budget at CRF 21; finish_video.sh now retries at 23.

## Datum (PR #109) — examples/datum
- Datum plays its own context sequencer, so the MIDI clip is empty. Gate `seqRun` 0 → 1 at beat 0.02; without the
  gate it plays before the transport and bar 1 has to be found by hand.
- Turn the Reference Sub off (`state.refBassMode "0"`, `bundle.refBassMode "Off"`): left on, it drones under the
  kicks (and it isn't automatable, so the set can't switch it off mid-take).
- Takes: Neuro Core 52 (Harmonic core) on SCULPT, Twin-T 909 Club on ANATOMY, Birch 22 Studio (Membrane) on
  SCULPT. The COMPOSE shot was a fourth take: the Membrane set with the editor switched to COMPOSE (AX "COMPOSE"
  button) and the transport left stopped, so the sequencer ran free; its bar 1 is a step-1 hit picked by hand
  (`takes.compose.onset`).
- Window 1280x781 at (1240, 580). Lane offset 4. Editor background 0x0b0d12.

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

## Not yet treated
- Ligature and Valence: no QA set yet — clone a device and add profiles.json + preset2state entries first.
- Ligature's editor is 1240 pt wide, so a full view comes out at 2480 px, under the site's 2560 minimum for full
  views. Check whether its editor can be enlarged before capturing; if it can't, use session shots and 1:1 details
  for the gallery instead of full views.
