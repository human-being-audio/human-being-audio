# Site wiring, review and release

## media.mjs entry

Copy the `datum` entry in `web/lib/media.mjs` and change it. Shape:

```js
"<slug>": {
  video: {
    title: "<Product> in Ableton Live 12",
    badge: "Watch it <verb>",              // "Watch it print", "Watch it hit", "Watch it colour"
    seconds: 36,                            // integer, within 1 s of the MP4's real length (the test reads mvhd)
    width: 1920, height: 1080,
    poster: "/media/<slug>/<slug>-demo-poster.webp",
    sources: [                              // WebM first, MP4 as the universal fallback (the test checks the order)
      { src: "/media/<slug>/<slug>-demo.webm", type: 'video/webm; codecs="vp9, opus"' },
      { src: "/media/<slug>/<slug>-demo.mp4", type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"' },
    ],
    caption: "Recorded live in Ableton Live 12 at 172 BPM: ...",   // what plays, in order, all true
  },
  gallery: [ /* make_gallery.py prints these: src, width, height, detail, label, alt */ ],
},
```

Then run `cd web && node --test tests/`. The media tests walk every `PRODUCT_MEDIA` entry, so a new entry is
covered without touching the test file.

What the tests enforce: every file exists; poster and gallery dimensions match the WebP headers; each video ≤ 12 MiB
and each image ≤ 400 KB; full views ≥ 2560 wide and details ≥ 1920; every shot has a label and a unique alt longer
than 40 characters; the MP4 runs within 1 s of `seconds`. The homepage reads `PRODUCT_MEDIA[slug]` for every card,
so no page code changes.

## Alt text and captions

Write each alt from the PNG, not from memory: name the preset, the view, and what the shot shows. Only claim what
is visible or in the source (voice counts, engine names, which parameters the set automated). Say "the reese
spectrum as it is coloured" rather than guessing which trace is dry.

## Review (required before the PR)

Spawn one review subagent with: the commit, the PNG originals of the gallery crops, the contact sheet of the
master, the poster, the automation per take, the presets' cores/engines, and the product source to check claims
against. Ask it to report only confirmed problems. Fix them (re-render captions and re-encode if a burned-in
caption was wrong), rerun the tests, then open the PR.

## Branches and PRs

- One branch and PR per product (`site/<slug>-media`). If the previous product's PR is still open, stack on its
  branch and set the PR base to it, so each diff shows only its own product.
- No attribution lines in commits or PRs. Commit/push/PR is part of this flow; merging waits for the user.
- Turn on the app's Auto-fix monitor for the PR (`ccd_pr` tools); Vercel and Codex bot comments need no action.

## Merging (only when the user says so)

The repo requires branches to be up to date with `main`. Merging a stack one PR at a time stalls: after the first
merge the next is behind. What worked:
1. Merge the bottom PR (`gh pr merge N --merge`).
2. Point the next PR at `main` (`gh pr edit N+1 --base main`) and update it (`gh pr update-branch N+1`).
3. For the PR above that, merge the lower PR's updated head into its branch and push, retarget it to `main`, and
   enable auto-merge on it alone. When it lands, GitHub marks the lower PR merged too, because its head is now
   in `main`.

## Deploy check

After the merge, confirm Vercel built production for the merge commit: `list_deployments` (project
`prj_uzE0v9mlYNm0Yy3D0ihvLxN8PgqV`, team `team_4sAJbqfLyGTaNMkhcVtUr8F0`, target production) and look for the
merge SHA in READY state. If it's missing (it happened once), ask, then `create_deployment` from `main`. Then curl
the live files (`https://humanbeingaudio.com/media/<slug>/<slug>-demo.mp4` → 200 with the right size) and check
the homepage HTML references them.
