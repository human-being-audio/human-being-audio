# Per-product notes

What was captured, what worked, and what to watch for. Window sizes are the plug-in window including its 19-pt
title bar; positions are where the sets put it (right half of a 2560x1440 display).

## Livecut Redux (PR #100, re-cut #103)
- No preset2state tool (Livecut has no `core/include`): give its tracks `state` values only, no `preset`.
- Effect on an audio track playing a license-clean break (`stem-break.wav` from build_stems.sh, or the showcase
  StudioDrumKit). Takes per slicer mode; the Impact take ran 7 dB quieter (use `gainDb`).
- The Recut counters stayed at 0 in Live during capture (reported, not fixed in the plug-in session).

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

## Torus Glide (PR #106)
- Founder: show the internal generation; MIDI notes that rise inside the manifold sound wrong. Latch `padHold`
  (Drone Hold) with no clip notes and automate padX/padY. Gate it: padHold 0 at beat 0 → 1 at beat 0.02, so the
  drone starts with the transport and the edit finds bar 1.
- The catalog said "Five timbres"; it has seven (flagged, not fixed).

## Strike Body (PR #107)
- One instance per drum voice: a kit is several MIDI tracks, each with its own preset (spec `tracks` list).
- Vercel skipped the production deploy after the merge; redeploying main fixed it.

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

## Prism Vein (PR #110) — examples/prism-vein
- Effect on dry stems: reese through Iridescent F Min9 (COLOR view), chords through Glass Halo Freeze (LATTICE
  view, AX "LATTICE"), saw fifths through Live 0ms Neuro Jam (Harmonic Comb).
- Keep the source up front: Color ~0.5, Source (`inHarmMix`) ~0.7. With no MIDI held, "MIDI + Keys" uses the
  preset's chord keys, so pick presets whose keys suit the stem (F-minor-safe: 01, 05, 06, 12, 20, 22).
- No QA set: the device is cloned from Pole Field (profiles.json). Window 1280x781 at (1240, 580). Lane offset 4.

## Not yet treated
- Ligature and Valence: no QA set yet — clone a device and add profiles.json + preset2state entries first.
- Ligature's editor is 1240 pt wide, so a full view comes out at 2480 px, under the site's 2560 minimum for full
  views. Check whether its editor can be enlarged before capturing; if it can't, use session shots and 1:1 details
  for the gallery instead of full views.
