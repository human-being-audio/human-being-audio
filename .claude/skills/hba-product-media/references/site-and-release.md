# Site wiring, review and release

## media.ts entry

Start with the existing entry in [web/lib/media.ts](../../../../web/lib/media.ts). Use the
`livecut-redux` entry as the example for a longer narrated performance.

- Keep the `session` helper and its WebM-first sources. It defaults to a separate Ableton Live 12
  session. Pass `null` as the last argument for harness captures. Write a standalone `posterAlt`
  when the art differs from the series template. The helper appends “above a waveform”.
- Set `seconds` from the finished file, align chapters to actual cuts and supply the English
  `-demo.vtt`. Check the video upload date for a new film. Preserve it for unrelated releases.
- Check [the duration and size tests](../../../../web/tests/media.test.ts) before locking the edit.
  The usual session is 56 seconds. Livecut has an explicit allowance up to 90. For a longer edit on
  another product, update its expectations and chapter checks without relaxing limits for the rest.
  Each web encode must fit 12 MiB and each image 400 KiB.
- From `web/`, run `npm test` and exercise the affected playback, caption and structured data checks
  on desktop and mobile. For Livecut, run
  `npm run test:e2e -- product-media.spec.ts website-sweep.spec.ts -g "Livecut Redux demo|timezone VideoObject"`.
  Watch with captions enabled to check timing, wraps and clearance above the shot labels.

The homepage uses the 1920×1080 editor still at `/media/<slug>/<slug>-card.webp`. Keep the titled demo poster on the product page.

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

Use the [landing skill](../../hba-landing-prs/SKILL.md) for the squash merge queue. For stacked PRs, wait for the bottom PR to land (or retarget and rebase/update the next PR once
it does), and monitor the queue with `python3 factory/release/queue_status.py`.

## Deploy check

After the merge, confirm Vercel built production for the merge commit: `list_deployments` (project
`prj_uzE0v9mlYNm0Yy3D0ihvLxN8PgqV`, team `team_4sAJbqfLyGTaNMkhcVtUr8F0`, target production) and look for the
merge SHA in READY state. If it's missing (it happened once), ask, then `create_deployment` from `main`. Then curl
the live MP4, WebM, VTT and poster and compare them with the merged files. Check that the product page serves
the new film and the homepage still uses the editor card.
