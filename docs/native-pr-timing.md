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

## A pull request that checks every product

On December 13 and 14, 2026 (Eastern), a pull request that selected every product waited 41 to 61 minutes for three Ubuntu x64 batches of nine or ten products. clang-tidy (`studio-lint`) took 22 to 25 minutes of each 47 to 50 minute batch on main's build: about 32 of each product's 55 to 142 units are the shared modules' (the kit, the plug-in host, the every-product program tests and the CLAP probe), and all 27 product builds that compile them checked them. Since then one product of each run checks them (`native.py`'s `lint_shared`, the last plug-in product of the last Ubuntu batch). Every other product checks its own units, the module tests its own CMake names, and the two tests that read its generated `studio/Product.h`. A pull request also deals its Ubuntu products into batches of five instead of ten. The merge queue and main keep ten.

| Measurement | Before: PR 49207692745 | Before: main 49207533346 | After: PR 49225094549 |
| --- | ---: | ---: | ---: |
| Time until the last job finished | 48.5 min | 51.6 min | 27.3 min |
| Slowest Ubuntu x64 job | 47.8 min | 50.0 min | 26.5 min |
| Ubuntu x64 jobs | 3 | 3 | 6 |
| Sum of Ubuntu x64 job times | 116.6 min | 144.8 min | 121.6 min |
| clang-tidy, all Ubuntu products | — | 71.0 min | 35.3 min |

All three ran every product with full lint: the two pull requests each changed a file every unit's check reads (CMake, the workflow), and main's build always does. Runner waits were under a minute for every Linux job. With shared lint, a product's clang-tidy step took 0.6 to 1.9 minutes (Livecut Redux 2.2), and the shared product's took 3.1 (Remanence: 60 units). On main it took 2.2 to 2.8. The rest of a batch is the build (1.4 to 5.0 minutes a product on the pull request, depending on how much of main's ccache matches its base) and the tests (up to 2.7 minutes, Livecut Redux). The RealtimeSanitizer job took 10.4 minutes and the Windows sample 10.3, so they finished well before the Ubuntu batches.

Before: [PR run 49207692745](https://github.com/human-being-audio/human-being-audio/actions/runs/49207692745) at `f12cb01cd2`, [main's build 49207533346](https://github.com/human-being-audio/human-being-audio/actions/runs/49207533346) at `70d683d291`. Two more all-product pull requests that day took 41.2 minutes ([49215536221](https://github.com/human-being-audio/human-being-audio/actions/runs/49215536221)) and 61.4 ([49201879566](https://github.com/human-being-audio/human-being-audio/actions/runs/49201879566)). After: [PR run 49225094549](https://github.com/human-being-audio/human-being-audio/actions/runs/49225094549) at `86024e4e5d`. This is one paired observation; ccache state and runner load change later results.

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
