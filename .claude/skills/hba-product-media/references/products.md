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

## Pole Field (PR #104)
- Effect on long-note stems (reese, fifths, chords). Lane offset 4.
- Founder: drop the "Neuro Chew" preset (harsh); long notes with modulation are where it shines. Showcase clip 1
  became "Ocean Halo Long Notes".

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
