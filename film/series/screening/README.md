# Product Sessions screening room

Open `index.html` directly in a browser. Keep it next to `Sessions/` and `Current/`. Playback, captions, fonts and notes all work offline. Drafts show new music alongside footage recorded separately in Ableton Live. The current cuts are copies of the website films for comparison.

**Play all** starts at the first ready draft and plays the new cuts in sequence. Choose a product to leave the queue. **A** and **B** switch between Draft and Current. Each remembers its own playhead while the page is open. Use **1–6** for chapters, the left and right arrows for products, and **?** for help. Browser controls take over the arrow keys when the video has focus.

**N** pauses and inserts a timestamp and version into the selected product’s notes. **Export notes** downloads a Markdown file covering all products. Notes are stored in this browser when local storage is available. Export them before moving the page, changing browsers or closing a private window.

## Build

Run from `film/` in a checkout with the prepared mark and fonts in `public/`. The generator uses Python 3.12 and the standard library. Run it with `--preview` and refresh the browser to include newly completed drafts during rendering. The final build checks for a nonempty MP4, JPG, VTT and SRT per draft. It writes `index.html` and copies current movies and posters from `web/public/media/` into `Current/`. It leaves `Sessions/` untouched.

```sh
dest="$HOME/Movies/HBA - Product Sessions"
python3 series/screening/screening.py --preview "$dest"
python3 series/screening/screening.py "$dest"
python3 -m unittest discover -s series/screening
node series/screening/verify.cjs "$dest"
```

The browser check uses the website’s installed Playwright package and headless Chrome in a fresh browser profile. It needs Datum and at least one other finished draft. It checks every current and available draft source, chapter jumps, position recall, captions, playlist advance, note persistence and export. It does not write notes to the reviewer’s profile.
