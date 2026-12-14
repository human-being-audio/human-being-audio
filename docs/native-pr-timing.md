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

On December 13, 2026 (Eastern), the website check (`.github/workflows/website.yml`) was measured as a `checks` job (lint, the release-list check, unit tests, typecheck) beside two `browser` jobs, each building the site and running half of the 98 Playwright tests (`--shard`, two workers each). Wall time runs from the first website job's start to the last one's end; browser time is the slower shard's `npm run test:e2e` step.

| Measurement | Before: one job, 20 green runs | Two shards: 10 attempts | Four shards: 10 attempts |
| --- | ---: | ---: | ---: |
| Wall time, median (range) | 268 s (228–319) | 177 s (151–224) | 162 s (136–187) |
| Browser tests, median (range) | 176 s (152–224) | 103 s (83–123) | 78 s (59–86) |
| Runner time a run costs, median (range) | 268 s (228–319) | 391 s (350–438) | 638 s (553–720) |
| Runners held at once | 1 | 3 | 5 |

Three shards, in one run, took 172 s wall and 94 s of browser tests. Each shard starts its own server cold, so more shards do more work: CI's per-test times sum to a median of 342 s a run with two shards and about 450 s with four. Each browser job spends 68 s (52–103) before its tests start: checkout 22 s (19–43), Ubuntu packages 11 s (8–33), build 14 s, `npm ci` 10 s. The packages step really installs (17 upgraded, 10 new, 36 MB), so its saving waits for main's package cache (`.github/actions/apt-packages`).

Two tests that each walk every product are 30% of the test time on CI: `product-media.spec.ts:171` (44.4 s on the phone, 27.9 s on desktop) and `catalog.spec.ts:284` (37.3 s on desktop, 28.4 s on the phone), from run 49208611315.

Before: Studio checks runs [49181937522](https://github.com/human-being-audio/human-being-audio/actions/runs/49181937522) to [49202325159](https://github.com/human-being-audio/human-being-audio/actions/runs/49202325159), job `website / catalogue`. Two shards: [run 49209491329](https://github.com/human-being-audio/human-being-audio/actions/runs/49209491329), attempts 1–10, at `3f7272b79e`. Four shards: [run 49203980678](https://github.com/human-being-audio/human-being-audio/actions/runs/49203980678), attempts 1–10, with the press-kit test sending its `HEAD`s together (not kept). Three shards: [run 49202545026](https://github.com/human-being-audio/human-being-audio/actions/runs/49202545026).
