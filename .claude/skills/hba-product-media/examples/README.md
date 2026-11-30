# Worked examples

The configs behind two shipped treatments. Copy the closer one and change it.

- `datum/` — an instrument that plays its own sequencer (PR #109). Three sets (`set-*.json`), the cut
  (`video.json`), captions and gallery. The fourth take, `compose`, has no set of its own: it is the Membrane set
  with the editor switched to COMPOSE and the transport left stopped, so `video.json` gives its bar 1 by hand.
- `prism-vein/` — an effect on dry stems (PR #110). Render the stems first with
  `scripts/build_stems.sh ~/.cache/hba-media/stems`.

Order of use: `set-*.json` → make_live_set.py → capture → check_takes.py → `captions.json` → captions.mjs →
`video.json` → build_video.py → finish_video.sh → `gallery.json` → make_gallery.py.
