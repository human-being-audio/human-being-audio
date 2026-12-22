# Worked examples

For a new narrated film, start with [Livecut Redux 3.0](../../../../film/livecut/README.md).
The three older examples below cover Ableton capture, automation and gallery framing.

- `kick-stencil/` — an instrument triggered by MIDI clips in Kit mode (studio kit workflow; `seqRun` is non-automatable, so
  `set-*.json` drive kicks from MIDI notes 36/37 with `seqRun` and `refBassMode` off in `state`). Three sets
  (`set-*.json`), the cut (`video.json`), captions and gallery. The fourth take, `compose`, has no set of its own: it is
  the Membrane set with the editor switched to the Compose page.
- `prism-vein/` — an effect on dry stems (PR #110). Render the stems first with
  `scripts/build_stems.sh ~/.cache/hba-media/stems`.
- `cutline/` — a sequencer on the studio kit editor (2026-12-01): a macro build, the PLAY pad played by automation
  (choice values at the middle of their bands), and held chords through the MIDI Slicer. Its gallery re-shoots only
  the two session shots and the poster; shots 02–07 come from the editor's harness.

Order of use: `set-*.json` → make_live_set.py → capture → check_takes.py → `captions.json` → captions.mjs →
`video.json` → build_video.py → finish_video.sh → `gallery.json` → make_gallery.py.
