# What the shared C++ checks cost on a normal PR

On November 22, 2026, we ran the same [two-line Pole Field test change](https://github.com/human-being-audio/human-being-audio/pull/25/files) against the previous studio pipeline and the shared LLVM pipeline. It adds a 257-frame host buffer to a sample-for-sample DSP comparison. Both runs passed on GitHub-hosted runners.

| Measurement | Before | After | Difference |
| --- | ---: | ---: | --- |
| Time until the last Actions check finished | 15m 33s | 10m 43s | 4m 50s shorter (31.1%) |
| Sum of elapsed job times | 61m 35s | 27m 09s | 34m 26s shorter (55.9%) |

Wall time starts when GitHub creates the PR workflow and ends when its last executed job finishes. The job sum counts concurrent jobs independently. It excludes skipped jobs, queue waits before a job starts, Vercel deployments and billing multipliers. This is one paired observation. Runner load and cache state can change subsequent results.

| Quality work on this PR | Elapsed |
| --- | ---: |
| [Format job](https://github.com/human-being-audio/human-being-audio/actions/runs/45072031923/job/137360977272) | 0m 10s |
| [clang-tidy step inside the Ubuntu build](https://github.com/human-being-audio/human-being-audio/actions/runs/45072031923/job/137360977326) | 0m 03s |
| [Ubuntu RealtimeSanitizer job, including setup, build and tests](https://github.com/human-being-audio/human-being-audio/actions/runs/45072031923/job/137360977435) | 1m 53s |

The format and sanitizer jobs run alongside the platform builds. clang-tidy reuses the normal Ubuntu build's compilation database. The selector runs the affected plugin and still runs every plugin for shared native changes. This comparison includes the effect of selecting jobs as well as the LLVM work.

Before runs at `c00d33b9b4`. [Actions run 45067344066](https://github.com/human-being-audio/human-being-audio/actions/runs/45067344066) · [Actions run 45067344051](https://github.com/human-being-audio/human-being-audio/actions/runs/45067344051)

After run at `07b302e495`. [Actions run 45072031923](https://github.com/human-being-audio/human-being-audio/actions/runs/45072031923)

## The website check

On December 13, 2026 (Eastern), the website check (`.github/workflows/website.yml`) became a `checks` job (lint, the release-list check, unit tests, typecheck) beside four `browser` jobs, each building the site and running a quarter of the 98 Playwright tests (`--shard`, two workers each). Wall time runs from the first website job's start to the last one's end; browser time is the slowest shard's `npm run test:e2e` step.

| Measurement | Before: one job, 20 green runs | After: five jobs, 10 attempts of one run |
| --- | ---: | ---: |
| Wall time, median (range) | 268 s (228–319) | 162 s (136–187) |
| Browser tests, median (range) | 176 s (152–224) | 78 s (59–86) |
| Runner time a run costs, median (range) | 268 s (228–319) | 638 s (553–720) |
| Runners held at once | 1 | 5 |

Three of the ten attempts took 180 s or more. Each browser job spends about 75 s before its tests start: checkout 23 s (18–49), Ubuntu packages 17 s (9–29), build 16 s, `npm ci` 10 s. The shards are uneven: Playwright splits the tests in file order, so the first and third shards, which start with `catalog.spec.ts` on desktop and on the phone, take 49–86 s and the other two 36–70 s.

Before: Studio checks runs [49181937522](https://github.com/human-being-audio/human-being-audio/actions/runs/49181937522) to [49202325159](https://github.com/human-being-audio/human-being-audio/actions/runs/49202325159), job `website / catalogue`. After: [run 49203980678](https://github.com/human-being-audio/human-being-audio/actions/runs/49203980678), attempts 1–10, at `c0c5446cc9`.
