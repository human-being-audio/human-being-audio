# Product Sessions screening room

Open `index.html` directly in a browser. Keep it next to `Sessions/` and `Current/`. Playback, captions, fonts and notes all work offline. Drafts show new music alongside footage recorded separately in Ableton Live. The labels reflect the original review. **Current** holds the website films that preceded Product Sessions. **Draft** plays the new cuts.

**Play all** starts at the first ready draft and plays the new cuts in sequence. Choose a product to leave the queue. **A** and **B** switch between Draft and Current. Each remembers its own playhead while the page is open. Use **1–6** for chapters, the left and right arrows for products, and **?** for help. Browser controls take over the arrow keys when the video has focus.

**N** pauses and inserts a timestamp and version into the selected product’s notes. **Export notes** downloads a Markdown file covering all products. Notes are stored in this browser when local storage is available. Export them before moving the page, changing browsers or closing a private window.

## Build

Run from `film/` with the prepared mark and fonts in `public/`. The generator uses Python 3.12 and the standard library. To refresh an existing screening, point it at the folder containing `Current/` and `Sessions/`. It replaces `index.html` and leaves both media folders unchanged.

```sh
archive="$HOME/Movies/HBA - Catalogue 2026-12-14/Sessions"
python3 series/screening/screening.py "$archive"
```

For a new screening, supply the original comparison folder once. The generator copies the archived `<slug>.mp4` and `<slug>.webp` files into a new `Current/`. It rejects `--originals` if that folder already exists. If any original is empty or missing, restore it from the archive. The website media can change independently.

```sh
dest="$HOME/Movies/HBA - Product Sessions - Next"
python3 series/screening/screening.py "$dest" --originals "$archive/Current" --preview
```

While drafts render, repeat the first command below and refresh the browser. Omit `--preview` when all films are ready to require a nonempty MP4, JPG, VTT and SRT per draft. Both modes require the complete comparison set.

```sh
python3 series/screening/screening.py "$dest" --preview
python3 series/screening/screening.py "$dest"
python3 -m unittest discover -s series/screening
node series/screening/verify.cjs "$dest"
```

The browser check uses the website’s installed Playwright package and headless Chrome in a fresh browser profile. It needs Kick Stencil and at least one other finished draft. It checks every current and available draft source, chapter jumps, position recall, captions, playlist advance, note persistence and export. It does not write notes to the reviewer’s profile.
