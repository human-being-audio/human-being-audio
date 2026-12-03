# Project audit, 2026-12-03

This audit covered the whole repository: the 13 products, the shared modules, CI, the factory scripts, the website and the docs. The items below were left for the owner because they change behaviour, versions, shipped content or someone's workflow; the mechanical fixes went in with this change. Items marked (fixed) were then fixed in the follow-up pull request, each with a line on what changed; the rest are still open.

## Broken

**1. Strike Body strikes the preview hit twice on Mutate and on "Start from".** (fixed)
- Fixed: The preset menu no longer strikes; `applyParamsBatch` strikes once, at `kShownVelocity`. A test checks that Mutate and Start from strike once at that level. It cannot reach the menu's popup callback, so it passes either way.

**2. Cutline presets save and restore Hold and the other pad gestures.** (fixed)
- Fixed: Preset load, save and `serialisePreset` skip `isPerformanceParam`, so presets neither carry nor release Hold and the pad. Tested.

**3. Strike Body and Cutline sessions keep the instance's values for parameters the session lacks.** (fixed)
- Fixed: Not as described: in JUCE 9.0.6 `replaceState` already gives a parameter the session lacks its default, and tests in Cutline and Strike Body now pin that. Strike Body adds Pole Field's default-fill loop anyway, so it doesn't rely on that detail. Strike Body's real bug was elsewhere: sessions from every release so far (1.0.0–1.0.4) store 1.x units, so Tension 78 or Body Decay 146 loaded clamped to the end of the range. `migrateLegacySession` now converts a 1.x session (recognised by `macroPunch`) through the 1.x preset parser, keeping Quality and Bypass. Tested.

**4. Ligature's A/B slots survive a session restore.** (fixed)
- Fixed: `Document::resetHistory()` (`history_ = {}`) replaces `clearHistory()` in non-undoable loads and in `mirror`, so neither A/B slot keeps the replaced song. Tested.

**5. The website hides a product's Buy button whenever its GitHub release is missing.** (fixed)
- Fixed: Buy shows whenever this deployment's store sells the product, with or without a GitHub release (`productOffer` in `store.mjs`).

**6. Bench clicks when a slot changes module.** (fixed)
- Fixed: The outgoing module keeps running for the 8 ms and crossfades into the new one, Bypass counting as the dry signal; a change during a fade waits for it, so at most two modules run. A test switches nine times through a steady sine: the largest sample step fell from 0.158 to 0.0124, under the modules' own 0.0127.

**7. Continuum does not recall a sculpture captured from the input.** (fixed)
- Fixed: A live capture is written once as a float WAV to `~/Music/Human Being Audio/Continuum/Captures/` (through a temporary file, named by its audio), before the session refers to it. The session keeps its path, name, tempo and bars and sculpts it again on reopen. A capture of the built-in stem writes no file: the session keeps which loop it was and renders it again. A missing file opens as before, with no sculpture. Opening an audio file forgets the capture. Live captures are never cleaned up. Tested both ways.

**8. A fresh Pole Field instance shows "Neuro Chew" but plays the defaults.** (fixed)
- Fixed: The `Presets` constructor loads the preset a new instance shows, so it plays Neuro Chew's values, routes and macros; a host restore still replaces everything. Tested.

**9. Torus Glide shows two bypass switches in hosts.** (fixed)
- Fixed: `getBypassParameter()` returns `bypass`, and Undo and A/B now leave Bypass alone, as Strike Body's do. Tested.

**10. Three hand-made drag-outs skip the Linux X11 pointer release.** (fixed)
- Fixed: All four drags call `releasePointerForFileDrag` on Linux after they mark the drag, as the kit's `DragOut` does. Built only on macOS here; the Linux branch is the kit's call.

**11. Datum's starting points change parameters without host gestures.** (fixed)
- Fixed: Each changed parameter gets a begin/end gesture, and unchanged ones are skipped. Tested: before, 77 changes landed outside a gesture.

**12. A Quality change in Valence records an undo step that does nothing; in Datum it clears redo.** (fixed)
- Fixed: Valence and Datum skip Quality in `begin` and `beginNudge`, and Valence stamps coalescing with `currentTimeMillis`. Tested in both.

**13. Cutline's preset fingerprint cache ignores the parameters it renders.** (fixed)
- Fixed: The key hashes `serialisePreset(preset)`, so it changes with every value the render reads. Tested.

**14. The kit reads `Context::dropTarget` as an index without a bounds check.** (fixed)
- Fixed: `Context::eraseModTargets` clears `dropTarget` when it removes a target, and `landingTarget()` bounds-checks it. Every kit reader and Valence's bench use them.

**15. `OfflineWavWorker` can force-kill its render thread.** (fixed)
- Fixed: The destructor waits (`stopThread()`) and never kills the thread. Every render checks `RenderCancel` every 256–512 frames except Continuum's automatic Sculpt step, which ends in bounded time. Tested.

## Store and website

**16. `store.py` loses Polar's error text.** (fixed)
- Fixed: `_urlopen` returns an `HTTPError`'s status, headers and body, so Polar's reason reaches the error message. Whether Polar accepts urllib's default `User-Agent` is still unchecked.

**17. Opening an edition copies every product's read-me note into All Plugins.** (fixed)
- Fixed: `open_edition` copies only files named as one of the product's store installers (`release.is_store_file`). Not yet run against Polar.

**18. A retry after a partial delivery lists installers twice.** (fixed)
- Fixed: `upload_once` reuses a file that a target benefit already lists, uploaded and not archived, with the same name and SHA-256. Not yet run against Polar.

**19. A Preview deployment sends sandbox buyers back to the production site.** (fixed)
- Fixed: The checkout returns buyers to the request's own origin.

**20. Crawlers can create Polar checkouts.** (fixed)
- Fixed: Buy links carry `rel="nofollow"`, and `app/robots.js` disallows `/api/`.

**21. The thanks page counts a completed checkout on every load.** (fixed)
- Fixed: `TrackOnce` counts only when the URL carries a `checkout_id`.

**22. The website swallows store errors.** (fixed)
- Fixed: A malformed `POLAR_PRODUCT_IDS` is logged, and a refused checkout's error carries Polar's status and up to 500 characters of its body.

**23. Some visible copy is hard-coded where the catalogue could supply it.** (owner's call)
- Where: [Hero.jsx:87](../web/app/Hero.jsx#L87), [page.jsx:223](../web/app/page.jsx#L223)
- The hero says "three free to download"; that is correct today but not derived from `tier`. The bundle section prices every paid plugin as `priceOf(PAID_SLUGS[0])`; all ten are 19 today, but no test requires the paid prices to be equal.
- Fix: derive the free count from `studio.json`, and either test that paid prices are equal or word the bundle copy per product.

**24. Several website exports are used only in their own file or only by tests.**
- Where: [store.mjs:14-19](../web/lib/store.mjs#L14-L19), [dspMath.js:2](../web/app/learn/pole-field/dspMath.js#L2), [adaa.js:23](../web/app/learn/pole-field/dsp/adaa.js#L23), [FieldGuideCanvases.js:13](../web/app/learn/pole-field/components/FieldGuideCanvases.js#L13)
- `STORE` and `STORE_PLATFORMS` are used only inside `store.mjs`; `EDITION_SLUGS` only by `tests/store.test.mjs`. `dspMath.js` re-exports `NUM_STAGES`, which nothing imports from it. `BUCHLA_CELLS` and `prepareHiDpiCanvas` are used only in their own files.
- Fix: drop the `export` keywords and the `NUM_STAGES` re-export.

**25. `/api/releases` has no caller but an e2e test.** (owner's call)
- Where: [api/releases/route.js](../web/app/api/releases/route.js), [catalog.spec.ts:67](../web/tests/browser/catalog.spec.ts#L67)
- `git grep 'api/releases'` finds only the test.
- Fix: keep and document it if it is meant to be a public API. Otherwise remove it and have the test compare against `readCatalog()`.

**26. Polar's API version is pinned in two places.**
- Where: [checkout.mjs:5](../web/lib/checkout.mjs#L5), [store.py:33](../factory/release/store.py#L33)
- Both hold `POLAR_VERSION = "2026-10"`, so a bump must touch both.
- Fix: move it to `studio.json` `store` and read it from there.

**27. Four press screenshots show the editors from before the kit.** (owner's call)
- Where: [datum-interface.png](../products/datum/press/screenshots/datum-interface.png), [strike-body-interface.png](../products/strike-body/press/screenshots/strike-body-interface.png), [pole-field-interface.png](../products/pole-field/press/screenshots/pole-field-interface.png), [torus-glide-interface.png](../products/torus-glide/press/screenshots/torus-glide-interface.png)
- Nothing in the repository references them: `web/lib/productImages.mjs` imports only Bench's and Ligature's, and no README links these four.
- Fix: re-shoot them on the kit editors, or delete them.

## Release and factory

**28. Ligature Link is built but never packaged.** (owner's call)
- Where: [plugin/CMakeLists.txt:68-70](../products/ligature/plugin/CMakeLists.txt#L68-L70), [ligature README.md:47](../products/ligature/README.md#L47); packagers [macos-components.sh:89-91](../factory/release/macos-components.sh#L89-L91), [windows.nsi:49-52](../factory/release/windows.nsi#L49-L52), [linux.sh:7-8](../factory/release/linux.sh#L7-L8), [windows-bundle.nsi:59-62](../factory/release/windows-bundle.nsi#L59-L62), [release.yml:195-197](../.github/workflows/release.yml#L195-L197)
- `juce_add_plugin(LigatureLink PRODUCT_NAME "Ligature Link" … FORMATS VST3 AU Standalone)`, and the README tells users to "load the smaller **Ligature Link** plugin". Every packager handles only `$NAME`, as do the staging step in `bundle.yml:199-213` and the Windows signing list. Link was added in 3e98d74d (Nov 29), after `ligature/v2.0.0`, with bundle-ID suffix `.link` and plug-in code `LgLk`; the next Ligature release will leave it out.
- Fix: either package it (component packages, NSIS files, Linux folder, signing list, `verify_product` for its class IDs) or remove the README instruction.

**29. The macOS packager hard-codes which products take audio input.**
- Where: [macos-components.sh:85-87](../factory/release/macos-components.sh#L85-L87)
- `[[ $PRODUCT == livecut-redux || $PRODUCT == pole-field || $PRODUCT == prism-vein ]]` repeats what the `NSMicrophoneUsageDescription` check on the next line already decides. All five input products set `MICROPHONE_PERMISSION_ENABLED TRUE`, including at the released tags `prism-vein/v1.0.1`, `pole-field/v1.1.3` and `livecut-redux/v2.0.4`; Continuum and Bench already rely on the plist check alone.
- Fix: drop the slug list. Review it with care, because it decides signing entitlements.

**30. The single-product Windows installer lags the bundle installer.** (fixed)
- Fixed: The uninstaller removes the empty publisher folder, and the `MessageBox` has `/SD IDOK`.

**31. Old Livecut copies are removed only on macOS.** (owner's call)
- Where: [preinstall](../products/livecut-redux/packaging/macos/scripts/preinstall), [windows.nsi](../factory/release/windows.nsi), [linux.sh](../factory/release/linux.sh)
- The macOS preinstall removes Livecut 0.x copies (`com.seandearnaley.livecut`), which share plug-in IDs, so hosts would otherwise list the plug-in twice. The Windows and Linux installers have nothing equivalent, though Livecut's 0.5.0 and 0.7.0 release notes mention Windows.
- Fix: decide whether Windows needs the same cleanup.

**32. The showcase product list is kept in four places.**
- Where: [build_showcase.py:28-37](../factory/showcase/build_showcase.py#L28-L37), [native.py:39](../factory/quality/native.py#L39), [showcase CMakeLists.txt:15-22](../factory/showcase/CMakeLists.txt#L15-L22), [render_showcase.cpp:27-73](../factory/showcase/render_showcase.cpp#L27-L73), [clips_livecut.cpp:37-39](../factory/showcase/clips_livecut.cpp#L37-L39)
- `render_showcase.cpp` itself lists the products twice (the `renderProduct` lambda and the all-products list), and `test_native.py` checks only three of the lists. `renderLivecutClips` takes no repository root and finds its presets through `__FILE__`; the other seven take `repoRoot`.
- Fix: one `{slug, fn}` table in `render_showcase.cpp`, one list imported by the Python side, and `repoRoot` passed to the Livecut renderer.

**33. The release qualification steps are copied between workflows.**
- Where: [windows-test.ps1:6-16](../factory/release/windows-test.ps1#L6-L16) and [windows-bundle-test.ps1:32-42](../factory/release/windows-bundle-test.ps1#L32-L42); [release.yml:169-179](../.github/workflows/release.yml#L169-L179) and [macos-bundle-test.sh:54-61](../factory/release/macos-bundle-test.sh#L54-L61); [release.yml:226-232](../.github/workflows/release.yml#L226-L232) and [bundle.yml:355-366](../.github/workflows/bundle.yml#L355-L366)
- `Test-Signature` and `Invoke-Installer`, the auval/standalone/pluginval block, and the Linux install-and-verify steps each exist twice.
- Fix: shared helper scripts that both callers run.

**34. Small leftovers in `factory/release`.**
- Where: [bundle.py:40-42](../factory/release/bundle.py#L40-L42), [README.md:84](../factory/release/README.md#L84), [store.py:79-98](../factory/release/store.py#L79-L98)
- `bundle.paid()` only calls `release.edition_products`, which `store.py` calls directly. `fixtures/bundle-choices.plist` is a 9-plug-in capture with no Bench; the test passes because it reads the fixture's own list, but the README doesn't say it is partial. `Polar.upload` reads the whole installer into memory and hashes each part twice.
- Fix: inline `bundle.paid()`, note the partial capture in the README, and stream the upload with one hash per part.

## CI

**35. `MACOS_LONGEST_FIRST` has no rank for Continuum or Bench.**
- Where: [native.py:55-58](../factory/quality/native.py#L55-L58); already open in [ci-audit-2026-11-30.md](ci-audit-2026-11-30.md) row 15
- The tuple lists 10 products. Unranked products start first by design.
- Fix: let the weekly CI-health task rank both from measured timings.

**36. A new product never gets a ccache saved on `main`.**
- Where: [native.yml:11-22](../.github/workflows/native.yml#L11-L22), [native.yml:184-186](../.github/workflows/native.yml#L184-L186), [macos-product.yml:58-59](../.github/workflows/macos-product.yml#L58-L59)
- The push trigger excludes `products/**` and `studio.json`, so merging a new product never saves its ccache, and the restore keys are per product (`ccache-ubuntu-${{ matrix.product }}-`), so nothing falls back. On 2026-12-03 the cache list had no `main` ccache for Continuum or Bench on the Ubuntu, RTSan and Windows lanes, and none for Bench on macOS. Every PR touching either builds cold, JUCE, Visage and FreeType included.
- Fix: in `refresh_checks`, compare `studio.json` between base and head and refresh every lane for new products (and add `studio.json` to the push trigger). Or add a second restore key, `ccache-<lane>-`, so a new product at least reuses another product's FreeType and Visage objects.

**37. Tool settings files still start the full matrix.**
- Where: [native.py:13-14](../factory/quality/native.py#L13-L14), [native.py:55-58](../factory/quality/native.py#L55-L58)
- `.clang-format` and `.clang-format-ignore` only affect the format job, and `.clang-tidy` only the Ubuntu job, but all three are in `SHARED`. Each weekly re-ranking PR edits `native.py` and so triggers a full run of about 300 runner-minutes.
- Fix: route the format files to `format` and `.clang-tidy` to `ubuntu`. Consider moving `MACOS_LONGEST_FIRST` into a small data file that the planner reads.

**38. Livecut's RTSan tag list has drifted: 61 of 530 test cases never run under RTSan.** (fixed)
- Fixed: Livecut's RTSan suite is now an exclusion filter, `~[core]~[presets]~[timing]`: 525 cases run, up from 470.

**39. The Actions cache is full again.**
- Where: [ci-audit-2026-11-30.md](ci-audit-2026-11-30.md) row 4 (already tracked)
- On 2026-12-03 the cache held 10.0 GB in 75 entries. 3.45 GB of it was superseded per-commit ccache on `main`; `ccache-mac-*` held 22 entries for 11 products (5.9 GB, about 270 MB each). One macOS refresh writes about 3.4 GB, so two between weekly sweeps push the cache past the limit and older entries are evicted.
- Fix: delete the superseded entry right after each `main` save (needs `actions: write`), or run the dead-cache sweep after each refresh push.

**40. `bundle.yml` also pins the Windows toolchain.** (owner's call)
- Where: [bundle.yml:131](../.github/workflows/bundle.yml#L131), [bundle.yml:136](../.github/workflows/bundle.yml#L136); the owner decision in [ci-audit-2026-11-30.md](ci-audit-2026-11-30.md) names only `native.yml`, `livecut.yml` and `release.yml`
- `key: llvm-win64-23.1.6` and `key: ccache-win64-4.14.3` appear here too. Bundle's payload jobs run the release tag's `cmake/windows-release.ps1`, so after a bump the cache key (read from `main`) and the installer pins (read from the tag) disagree. The cache hits, never re-saves, and every run reinstalls the 1.1 GB LLVM package.
- Fix: include `bundle.yml` in the bump. Optionally key on `hashFiles('cmake/windows-release.ps1')` so there are no literal versions to keep in step.

**41. The universal macOS release ccache key ignores the macOS Visage patch.** (fixed)
- Fixed: The key also hashes `cmake/patches/macos/**`.

**42. The dead-cache check recognises only keys that end in a commit SHA.**
- Where: [ci_health.py:119-135](../factory/quality/ci_health.py#L119-L135)
- Superseded content-hashed entries on `main` are never flagged. On 2026-12-03 there were two `node-cache-Linux-x64-npm-*` entries on `main` with different lockfile hashes (111 MB each); setup-node has no restore keys, so the older one is dead.
- Fix: also treat an older entry in the same key family (`node-cache-`, `cpm-plugin-v3-<os>-`, `pluginval-<os>-`, `macos-ccache-tool-`) on the same ref as superseded.

**43. Only Livecut compiles its plugin sources with `-Werror=function-effects`.**
- Where: [livecut-redux CMakeLists.txt:153-158](../products/livecut-redux/CMakeLists.txt#L153-L158), [StudioHelpers.cmake:16-40](../cmake/StudioHelpers.cmake#L16-L40), [cutline CMakeLists.txt:12-13](../products/cutline/CMakeLists.txt#L12-L13)
- `hba_require_nonblocking` checks the engines. Livecut adds the flag to its own plugin sources, which hold `processBlock`; Cutline's `plugin/src` and the other products' plugin sources get no such check. Livecut also defines its plugin and tests inline (sources under `src/`), not through `hba_product_plugin`/`hba_product_tests`.
- Fix: decide whether `hba_product_plugin` should apply the check to every product, then move Livecut onto the shared helpers.

**44. Three products recompile the shared DSP tests.**
- Where: [tract-form tests/engine/CMakeLists.txt:2-4](../products/tract-form/tests/engine/CMakeLists.txt#L2-L4), [pole-field tests/CMakeLists.txt:10-13](../products/pole-field/tests/CMakeLists.txt#L10-L13), [cutline tests/CMakeLists.txt:18-19](../products/cutline/tests/CMakeLists.txt#L18-L19)
- They build `modules/dsp/tests/` (Gain, Adaa, Curve, DspModules) again, which the modules job already builds.
- Fix: drop them from the product test lists, unless running them in each product's build is deliberate.

**45. Eight products re-check `<NS>_BUILD_TESTS` inside `tests/`.**
- Where: [bench tests/CMakeLists.txt:1](../products/bench/tests/CMakeLists.txt#L1) and the same line in continuum, datum, ligature, lineage, prism-vein, strike-body and valence; [StudioProject.cmake:87-91](../cmake/StudioProject.cmake#L87-L91)
- `hba_product_tests` adds `tests/` only when the option is on. Cutline, Pole Field, Torus Glide and Tract Form don't re-check. Harmless.
- Fix: drop the redundant guards, or leave them.

## Versions and release notes

All items in this section are the owner's call: they set version numbers and what the next release notes say. `release.py` takes the version from `project()` and the notes from `docs/releases/<version>.md`.

**46. Prism Vein would ship a breaking release as 1.1.0 with wrong notes.** (owner's call)
- Where: [prism-vein CMakeLists.txt:5](../products/prism-vein/CMakeLists.txt#L5), [1.1.0.md:6](../products/prism-vein/docs/releases/1.1.0.md#L6)
- The notes say "New Factory Presets (28 → 32)". Commit e833cebe (#144) did the opposite: the 32 presets were replaced by 28 new ones, v1 presets are refused and logged, and v1 sessions load as the defaults (state version 2). The repo ships 28 presets; the last tag is `prism-vein/v1.0.1`.
- Fix: raise Prism Vein to 2.0.0 and write `docs/releases/2.0.0.md` covering the new 28-preset bank, refused v1 presets and v1 sessions loading as defaults.

**47. Livecut Redux is 2.1.0 in CMake but "3" in its code.** (owner's call)
- Where: [livecut-redux CMakeLists.txt:5](../products/livecut-redux/CMakeLists.txt#L5), [2.1.0.md](../products/livecut-redux/docs/releases/2.1.0.md), [preset.cpp:109-113](../products/livecut-redux/core/src/preset.cpp#L109-L113), [PluginProcessor.cpp:18](../products/livecut-redux/src/PluginProcessor.cpp#L18), [PluginProcessor.cpp:1117](../products/livecut-redux/src/PluginProcessor.cpp#L1117)
- There is no v2.1.0 tag; the last is `livecut-redux/v2.0.4`. The code refuses "not a Livecut Redux 3 preset (one from 2.1 or earlier …)" and says "Saved before 3.0", and the website's alt text says "Livecut Redux 3.0" (item 51).
- Fix: bump to 3.0.0 and fold `2.1.0.md` into `3.0.0.md`.

**48. Cutline's kit editor landed after v3.0.4 with no bump and no notes.** (owner's call)
- Where: [cutline CMakeLists.txt:5](../products/cutline/CMakeLists.txt#L5), [docs/releases](../products/cutline/docs/releases)
- CMake says 3.0.4, which matches tag `cutline/v3.0.4`. The kit editor rewrite (#140) came after it.
- Fix: bump (for example to 3.1.0) and add release notes.

**49. Pole Field, Datum and Torus Glide versions contradict their own code.** (owner's call)
- Where: [pole-field CMakeLists.txt:5](../products/pole-field/CMakeLists.txt#L5), [pole-field README.md:18](../products/pole-field/README.md#L18); [datum CMakeLists.txt:5](../products/datum/CMakeLists.txt#L5), [datum PluginProcessor.cpp:182](../products/datum/plugin/src/PluginProcessor.cpp#L182), [StateStore.cpp:128](../products/datum/plugin/src/StateStore.cpp#L128); [torus-glide CMakeLists.txt:5](../products/torus-glide/CMakeLists.txt#L5), [torus-glide PluginProcessor.cpp:263](../products/torus-glide/plugin/src/PluginProcessor.cpp#L263)
- Pole Field is 1.2.0, but its README says "Pole Field 2 reads only its own presets and sessions: those from 1.x load as defaults". Datum is 1.1.0, but its code converts "A Datum 1.x session" to "2.0's meaning". Torus Glide is 2.1.0, but says sessions from "2.1 and earlier are not converted", which reads as if the current version's own sessions don't load. None has been bumped since #120, despite the breaking kit moves.
- Fix: bump to 2.0.0, 2.0.0 and 2.2.0 (or 3.0.0), and update `studio.json` and the release data to match.

**50. Tract Form, Valence and Ligature notes don't describe their kit editors.** (owner's call)
- Where: [tract-form CMakeLists.txt:5](../products/tract-form/CMakeLists.txt#L5), [valence 2.0.0.md:4](../products/valence/docs/releases/2.0.0.md#L4), [ligature CMakeLists.txt:5](../products/ligature/CMakeLists.txt#L5)
- Tract Form is 2.1.0, Valence and Ligature 2.0.0. None of their notes cover the kit editors (#130, #134, #135, #139). Valence's notes claim an "8-Slot … 14 destinations" matrix; the code has 16 slots, 17 sources and 51 destinations. Ligature 2.0.0 is already tagged, so its kit editor and Ligature Link (item 28) need a new version.
- Fix: correct the notes, and bump versions or add an Unreleased section.

**51. The website's alt text names versions that aren't released.** (owner's call)
- Where: [catalog.mjs:17](../web/lib/catalog.mjs#L17), [catalog.mjs:149](../web/lib/catalog.mjs#L149)
- "Livecut Redux 3.0's stage" while CMake is 2.1.0 and the latest release is v2.0.4; "Lineage 2.0" while the site offers v1.0.3.
- Fix: remove version numbers from alt text, or keep them in step with releases.

## Products

### Tract Form

**52. Four Tract Form engine tests can never fail CI.**
- Where: [HarmonicTests.cpp:208](../products/tract-form/tests/engine/HarmonicTests.cpp#L208), [HarmonicTests.cpp:257](../products/tract-form/tests/engine/HarmonicTests.cpp#L257), [HarmonicTests.cpp:379](../products/tract-form/tests/engine/HarmonicTests.cpp#L379), [EngineTests.cpp:318](../products/tract-form/tests/engine/EngineTests.cpp#L318)
- They are tagged `[!mayfail]`, and their comments admit the checks miss (for example by +4.8 / +6.7 dB at HarmonicTests.cpp:208).
- Fix: assert the measured values with tolerances, or move them into the `tf-render` metrics.

**53. Tract Form's and Cutline's test fakes are compiled into the shipping plugin.**
- Where: [tract-form ui/CMakeLists.txt:8](../products/tract-form/ui/CMakeLists.txt#L8), [ui/CMakeLists.txt:12](../products/tract-form/ui/CMakeLists.txt#L12); [cutline ui/CMakeLists.txt:6](../products/cutline/ui/CMakeLists.txt#L6), [ui/CMakeLists.txt:10](../products/cutline/ui/CMakeLists.txt#L10), [ui/CMakeLists.txt:23-24](../products/cutline/ui/CMakeLists.txt#L23-L24)
- `fake_model.cpp` is part of `tf_ui` and `cl_ui`, which the plugins link; Cutline's also bakes the source-tree `CL_PATTERNS_DIR`/`CL_FILLS_DIR` paths into `cl_ui`. Ligature keeps its fake in a separate `lg_ui_harness` library ([ligature ui/CMakeLists.txt:36](../products/ligature/ui/CMakeLists.txt#L36)); Valence and Livecut keep theirs under `ui/tools/`.
- Fix: move both fakes into harness-only targets.

**54. Tract Form's preset fingerprint trusts a route map's stored count.** (fixed)
- Fixed: The loop clamps the count to `kMaxMapPoints`. Defensive only: preset JSON already refuses maps over 16 points, so there is no test.

### Ligature

**55. Ligature's `PluginModel` hard-codes the preset-name property.**
- Where: [PluginModel.cpp:191](../products/ligature/plugin/src/PluginModel.cpp#L191), [PluginProcessor.cpp:15](../products/ligature/plugin/src/PluginProcessor.cpp#L15)
- It writes `"presetName"` while the processor defines `kPresetNameProp`.
- Fix: share the identifier.

**56. Ligature's `processBlock` can grow the host's MIDI buffer on the audio thread.**
- Where: [PluginProcessor.cpp:201](../products/ligature/plugin/src/PluginProcessor.cpp#L201), [PluginProcessor.cpp:237](../products/ligature/plugin/src/PluginProcessor.cpp#L237), [PluginProcessor.cpp:299](../products/ligature/plugin/src/PluginProcessor.cpp#L299)
- It adds events to the host's `MidiBuffer` without `ensureSize`, which can allocate. Its own `bypassMidi_` is pre-sized (line 27). Other products do the same.
- Fix: decide on a studio rule (reserve in `prepareToPlay`, or accept host-owned growth) and apply it everywhere.

**57. Ligature's triple buffer may get two producers.**
- Where: [triple_buffer.h](../products/ligature/engine/include/lg/triple_buffer.h)
- `setStateInformation` and `songChanged` may run off the message thread while the timer publishes the `TripleBuffer`, which expects a single producer. This is speculative and unconfirmed.
- Fix: confirm which threads publish; if more than one can, serialise them.

### Valence

**58. 31 of Valence's 34 UI scripts cannot fail.** (fixed)
- Fixed: Valence's 25 screenshot and timing sessions moved to `tests/ui/sessions/`, outside the ctest glob. Of the 9 left, t1, t4, t8, lb, mc and m3 now `expect` measured values (t4's envelope steps were dragging the filter response; they now drag the envelope amount), and graph, motion and responses already did. Tract Form's three scripts and Ligature's `pages.txt` stay in ctest as smoke runs: they walk every page and fail only if the editor crashes.

**59. Valence keeps an old `userCurves` layer under the kit's shapes.**
- Where: [model.h:95-96](../products/valence/ui/include/vl/ui/model.h#L95-L96), [model.h:110-111](../products/valence/ui/include/vl/ui/model.h#L110-L111), [kit_model.cpp:455-456](../products/valence/ui/src/kit_model.cpp#L455-L456)
- The kit's `userShapes` overrides are marked `final` and forward to `userCurves`/`setUserCurves`.
- Fix: override `userShapes`/`setUserShapes` directly, as Tract Form does.

**60. Valence saves user presets through a file chooser and ignores write failures.** (fixed)
- Fixed: Valence saves through the same name dialog as Tract Form, via `Presets::save(name)`, which refuses an empty name and returns false on a failed write. As in Tract Form and Ligature, a failure is not shown to the user.

**61. Valence's WAV import changes parameters without a gesture or undo step.** (fixed)
- Fixed: The import's two parameter changes are wrapped in gestures, and a dropped file goes through `PluginModel::importUserWav`, which records one undo step if the import changed a parameter. Tested. The WAV itself is still not in the snapshot, so replacing one user table with another on the User WAV bank cannot be undone back to the old table.

**62. Valence's brand folder is incomplete.** (owner's call)
- Where: [valence brand/](../products/valence/brand)
- It has only `icon-1024.png` and two SVGs: no `build.py`, tile, `.icns` or press kit. Tract Form and Ligature have full kits.
- Fix: build the rest of the kit.

### Pole Field

**63. Pole Field's input snapshot drains the meter's queue.** (fixed)
- Fixed: `snapshotInput` keeps the peaks it drains, and the meter's next `update` takes them. Tested.

**64. Whether Pole Field allows modal loops depends on whether tests are built.** (fixed)
- Fixed: Pole Field, Cutline and Prism Vein set `JUCE_MODAL_LOOPS_PERMITTED=0`. The release preset builds tests, so their shipped binaries had modal loops on. Pole Field's and Cutline's Mac About tests did need a modal loop; they now run the main run loop, as Tract Form's identical test does. Ligature, the last, does the same for both its targets; its tests need no modal loop.

**65. Pole Field keeps its own copy of Tract Form's install script.**
- Where: [pole-field install.sh](../products/pole-field/tools/scripts/install.sh), [tract-form install.sh](../products/tract-form/tools/scripts/install.sh)
- The shared `PF_INSTALL_PLUGIN` option already installs on build.
- Fix: delete Pole Field's copy, or make one shared script.

### Datum

**66. Datum saves its routes and curves twice.**
- Where: [StateStore.cpp:97-99](../products/datum/plugin/src/StateStore.cpp#L97-L99), [StateStore.cpp:105-113](../products/datum/plugin/src/StateStore.cpp#L105-L113)
- `writeToTree` writes them inside `DatumStateJson` (via `serializePreset`) and again in `DatumRoutesJson` and `DatumModCurvesJson`.
- Fix: keep one copy, after checking which one recall reads and what older sessions carry.

### Strike Body

**67. Strike Body still feeds the removed Transient Microscope.**
- Where: [telemetry.h:18-23](../products/strike-body/core/include/sb/telemetry.h#L18-L23), [engine.cpp:687-843](../products/strike-body/engine/src/engine.cpp#L687-L843), [PluginProcessor.cpp:33-50](../products/strike-body/plugin/src/PluginProcessor.cpp#L33-L50), [PluginProcessor.cpp:198](../products/strike-body/plugin/src/PluginProcessor.cpp#L198)
- The engine fills the scope arrays through three scope delay lines and publishes them every block. `seedPreviewTelemetry` renders a whole Engine at construction and on every `setStateInformation` "so the 40 ms Transient Microscope is alive on open". The UI reads only `phaseLockPct` and `modeEnergy`.
- Fix: keep `phaseLockPct` and `modeEnergy`; drop the scope capture and the seeding.

**68. Every parameter change cancels the export render in Strike Body and Torus Glide.** (fixed)
- Fixed: Neither `parameterChanged` invalidates the export any more. Each model keys what it rendered and, every editor frame, marks the export stale once what is set differs and has held for 150 ms, as Datum does. Strike Body keys on `anatomyKey`, Torus Glide on the preset fingerprint's hash. Tested: before, automation kept the render from ever finishing.

**69. Strike Body has no test that the editor shows the values that played.**
- Where: [strike-body tests](../products/strike-body/tests); compare [datum PlayedTests.cpp](../products/datum/tests/ui/PlayedTests.cpp) and [torus-glide UiTruthTests.cpp](../products/torus-glide/tests/ui/UiTruthTests.cpp)
- Fix: add a played-values truth test like Datum's.

### Torus Glide

**70. Torus Glide's UI target doesn't list two of its headers.**
- Where: [ui/CMakeLists.txt:6-19](../products/torus-glide/ui/CMakeLists.txt#L6-L19)
- `src/hotspot.h` and `src/position.h` exist but are not in the source list.
- Fix: add them.

### Livecut Redux

**71. Livecut's Capture and Save path is reachable only from tests.** (owner's call)
- Where: [CaptureService.h:16-23](../products/livecut-redux/src/CaptureService.h#L16-L23), [CaptureService.h:38](../products/livecut-redux/src/CaptureService.h#L38), [CaptureService.cpp:106](../products/livecut-redux/src/CaptureService.cpp#L106), [PluginModel.cpp:203](../products/livecut-redux/src/PluginModel.cpp#L203)
- `requestCapture`, `requestSave`, `statusText` and `isBusy` are called only from `tests/CaptureTests.cpp`; the kit editor uses only `hasPhraseReady` and `prepareDragWav`. `juce::ThreadPool worker { 1 }` makes one thread per plugin instance for those four functions alone. `captured()` is set only by `requestCapture`, so in the shipping plugin it is always null, and the comment "Like Save, Drag exports the phrase Capture froze" is out of date.
- Fix: remove the Capture/Save path, the thread pool and their tests, unless the editor is meant to get them back.

**72. Most of Livecut's pad programs serve only tests and research.** (owner's call)
- Where: [PadPrograms.h](../products/livecut-redux/src/engine/PadPrograms.h), [PadPrograms.cpp](../products/livecut-redux/src/engine/PadPrograms.cpp) (208 lines), [PluginProcessor.cpp:723](../products/livecut-redux/src/PluginProcessor.cpp#L723), [research/gain/render.cpp:24](../research/gain/render.cpp#L24)
- The plugin uses only `PadProgram::cut`. `mapPad`, `padCaptions`, `padZone`, `sameDiscreteState` and PadGate's program switching (`pending`, `programChanged`, `alwaysEngaged=false`) are reached from `tests/engine/PadProgramsTests.cpp` (808 lines), `EngineSettingsTests.cpp`, `FractureIntegrationTests.cpp`, `ImpactEffectsTests.cpp`, the one-off `tools/migrate_presets.py`, and `research/gain/render.cpp`, which calls `mapPad(PadProgram::rush, …)` and which CI builds.
- Fix: cut PadProgram down to what the processor and research/gain use, and remove the dead tests. Delete or archive `migrate_presets.py`.

**73. Livecut stores display state that nothing reads.**
- Where: [DisplayState.h:56-63](../products/livecut-redux/src/DisplayState.h#L56-L63), [PluginProcessor.cpp:959-968](../products/livecut-redux/src/PluginProcessor.cpp#L959-L968), [PluginProcessor.cpp:1020-1024](../products/livecut-redux/src/PluginProcessor.cpp#L1020-L1024)
- `resonatorRetuning`, `resonatorPending`, `requestedEffectRoute` and `effectRouteTransition` are stored each block and never read. With `spectralStatusText` removed in this change, `spectralFftSize`, `spectralHop` and `spectralAvailability` have no readers either.
- Fix: drop the fields and their stores, which also saves atomic writes on the audio path.

### Cutline

**74. Cutline's telemetry fills fields the UI never reads.**
- Where: [model.h:44](../products/cutline/ui/include/cl/ui/model.h#L44), [model.h:85](../products/cutline/ui/include/cl/ui/model.h#L85), [Telemetry.h:58-81](../products/cutline/plugin/src/Telemetry.h#L58-L81), [stage.cpp:1338](../products/cutline/ui/src/stage.cpp#L1338)
- In `VisualsState`, `activePadProgram`, `midiPadMask`, `activeNotesLow`/`activeNotesHigh`, `lastBlockEvents` and `activityMask` are filled but no file under `ui/src` reads them. `ExportState::rendering` is never set, yet `stage.cpp` checks for it.
- Fix: drop the fields and their audio-thread stores; either set `rendering` while an export runs or remove the state.

**75. A Cutline matrix route change outside a matrix edit records no undo step.** (fixed)
- Fixed: `setModRoute` records its own undo step when no matrix edit is open; kit drags open one, so a drag is still one step. Tested.

**76. Cutline's snapshot tool exits 0 on a mistyped script path.** (fixed)
- Fixed: The tool returns 2 when it cannot open the script (ctest `ui.script.unreadable`), and the usage lists `--chord`.

### Lineage

**77. `ln-plugin-snapshot` is built but used by nothing.**
- Where: [plugin/CMakeLists.txt:72-74](../products/lineage/plugin/CMakeLists.txt#L72-L74), [tools/snapshot.cpp](../products/lineage/plugin/tools/snapshot.cpp)
- No test, script, workflow or doc refers to it.
- Fix: delete the target and the source, or register it as a test or document its use.

### Continuum

**78. Continuum's preset constructor can reach `exporter` before it exists.** (fixed)
- Fixed: The `Presets` constructor no longer applies a preset; the processor applies the first one in its constructor body, once every member exists.

**79. Running Continuum's preset generator alone overwrites the audited macros.** (fixed)
- Fixed: The generator runs `assign_macros.py --rewrite` at the end, and `assign_macros.py` writes the 4-space JSON the bank uses, so generating reproduces all 36 committed presets byte for byte. Bench's scripts still write 2-space JSON, so Bench's generator does not reproduce its bank's layout.

## Shared modules

### visage-ui and plugin-host

**80. Three `TabRow` setters are never called.**
- Where: [kit/controls.h:294-301](../modules/visage-ui/include/hba/kit/controls.h#L294-L301)
- `setRightAligned`, `setDots` and `setDotLevels` have no callers, so the dot and right-align drawing in `controls.cpp` never runs.
- Fix: delete them and their drawing, or use them.

**81. The X11 drag test covers a class no product uses.**
- Where: [X11FileDragTests.cpp:31](../modules/visage-ui/tests/X11FileDragTests.cpp#L31), [ui/controls.h:59](../modules/visage-ui/include/hba/ui/controls.h#L59), [datum tests/CMakeLists.txt:57-60](../products/datum/tests/CMakeLists.txt#L57-L60)
- The test drives `hba::ui::ActionButtonBase`, whose only user is this test; Datum builds it as `dt_x11_drag_tests`. The shipping drag-outs use `hba::kit::DragOut`.
- Fix: drive `hba::kit::DragOut` with Datum's fake model, then delete `ActionButtonBase`.

**82. Top-bar meters fall at different rates across products, and there are three dB converters.**
- Where: [kit top_bar.cpp:101-102](../modules/visage-ui/src/kit/top_bar.cpp#L101-L102), [ui/controls.h:28](../modules/visage-ui/include/hba/ui/controls.h#L28), [stereo_analysis.h:56](../modules/plugin-host/include/hba/host/stereo_analysis.h#L56), [gain.h:14](../modules/dsp/include/hba/dsp/gain.h#L14)
- Lineage, Pole Field and Tract Form feed the kit `TopBar` peaks that already fall at 30 dB/s (`updatePeakMeters`), and `TopBar` applies its own 36 dB/s fall on top. Bench and Continuum feed raw peaks. `hba::ui::linearToDb`, `StereoAnalyzerBase::linearToDb` and `hba::dsp::gainToDb` each convert to dB with different floors.
- Fix: choose one place for meter ballistics and one converter.

**83. The plugin-host targets don't declare what their headers include.**
- Where: [plugin-host CMakeLists.txt:31](../modules/plugin-host/CMakeLists.txt#L31)
- `hba_plugin_host` links only `hba_plugin_host_headers`, but its headers include `hba/core/*` (`offline_export.h`, `curve_store.h`, `user_library.h`), `hba/dsp/curve.h`, `hba/ui/*` plus Visage (`accessible_controls.h`, `plugin_editor.h`) and `StudioAbout.h`. They build only because every product links those itself.
- Fix: declare the dependencies on the targets.

**84. The shared curve-gesture code is tested only inside Tract Form.**
- Where: [movement_edit.h](../modules/visage-ui/include/hba/ui/movement_edit.h), [CurveEditTests.cpp](../products/tract-form/tests/ui/CurveEditTests.cpp)
- `hba::ui::edit` has no test under `modules/`.
- Fix: move the tests into `modules/visage-ui/tests`.

### dsp and core

**85. The modulation sum adds an out-of-range destination to the last one.** (fixed)
- Fixed: Such a route sends 0 and is left out of the sum. Tested.

**86. The frequency shifter's comment probably states the wrong transition band.**
- Where: [freq_shift.h:4](../modules/dsp/include/hba/dsp/freq_shift.h#L4), [freq_shift.h:36](../modules/dsp/include/hba/dsp/freq_shift.h#L36)
- The comment says "~20 Hz transition", but the code uses `k = tan²((1 - 80/fs)·π/4)`, which is hiir's transition of 40/fs; the lower edge is nearer 40 Hz.
- Fix: check against hiir's design formula, then correct the comment.

**87. `writeMapJson` does not reject non-finite values.** (fixed)
- Fixed: Non-finite values are written as 0, as `writeCurveJson` does. Tested.

**88. Two small inefficiencies.**
- Where: [oversampling.h:202](../modules/dsp/include/hba/dsp/oversampling.h#L202), [oversampling.h:296](../modules/dsp/include/hba/dsp/oversampling.h#L296), [user_library.h:76](../modules/core/include/hba/core/user_library.h#L76)
- `Oversampler::up` and `LocalOversampler::up` zero a 16-float `std::array` on every call or loop pass (no allocation). `parseNameList(root["favourites"].dump())` turns JSON back into text only to parse it again.
- Fix: skip the zeroing where every element is written; read the JSON node directly.

## Duplicated code

**89. Nine products keep their own modulator engine.**
- Where: [bn/modulators.h](../products/bench/core/include/bn/modulators.h), [cn/modulators.h](../products/continuum/core/include/cn/modulators.h), [ln/modulators.h](../products/lineage/core/include/ln/modulators.h), and the copies in datum, livecut-redux, pole-field, prism-vein, torus-glide and tract-form
- Bench's, Continuum's and Lineage's are identical apart from the namespace and include paths. `modLeader`, `modLengthQuarters`, `modUsesFreeClock`, `modRateHz` and `modSend` have no callers in Continuum or Bench, and `modLeader` none in Lineage. The porting guide now says to lift the engine into `hba_dsp`.
- Fix: lift the shared modulator code into `hba_dsp`. Until then, delete the unused helpers from the Continuum and Bench copies.

**90. The route and matrix stores are near-copies of one `StateMailbox` wrapper.**
- Where: `plugin/src/Matrix.{h,cpp}` in bench, continuum, cutline, lineage, strike-body and tract-form; `RouteStore.{h,cpp}` in [livecut-redux](../products/livecut-redux/src/RouteStore.h), [pole-field](../products/pole-field/plugin/src/RouteStore.h), [prism-vein](../products/prism-vein/plugin/src/RouteStore.h) and [torus-glide](../products/torus-glide/plugin/src/RouteStore.h); [cutline Matrix.cpp:21](../products/cutline/plugin/src/Matrix.cpp#L21)
- The four `RouteStore`s are identical apart from the namespace. Cutline's `Matrix` is a variant that re-parses a newline-joined string on every `macroNames()` call.
- Fix: one `hba::host::RouteStore<Routes, Names>` beside the shared `CurveStore`. Lift Livecut's copy: it is GPL-3.0 like `modules/`, while the other three are AGPL-3.0.

**91. `Hotspot` is copied in four products.**
- Where: [livecut-redux hotspot.h](../products/livecut-redux/ui/src/hotspot.h), [pole-field hotspot.h](../products/pole-field/ui/src/hotspot.h), [prism-vein hotspot.h](../products/prism-vein/ui/src/hotspot.h), [torus-glide hotspot.h](../products/torus-glide/ui/src/hotspot.h)
- 94 lines each, differing only in namespace, licence line and (after this change) Livecut's header comment. Every product's `Context` derives from `hba::kit::Context`, and the class uses only `ctx_.scale`.
- Fix: one `hba::kit::Hotspot`, lifted from Livecut's GPL-3.0 copy.

**92. The FNV hash seed is copied 20 times with a digit missing.**
- Where: [livecut theme.h:51](../products/livecut-redux/ui/src/theme.h#L51), [livecut kit_model.cpp:157](../products/livecut-redux/ui/src/kit_model.cpp#L157), [livecut OfflineRender.cpp:125](../products/livecut-redux/src/OfflineRender.cpp#L125), and 17 more occurrences in datum, lineage, pole-field, prism-vein, strike-body, torus-glide, tract-form and valence; compare [cutline vary.cpp:62](../products/cutline/core/src/vary.cpp#L62)
- `1469598103934665603ull` appears in 19 files across 9 products; FNV-1a's offset is `14695981039346656037`, which Cutline uses. The `Key` hasher in four `theme.h` files is the same copy. As a seed it still hashes, so nothing is broken, but correcting it changes every preset-fingerprint cache key.
- Fix: one shared hasher with the correct offset, accepting that cached fingerprints are rebuilt once.

**93. Tract Form keeps a private, drifted copy of the shared modulation matrix.**
- Where: [tf/modulation.h](../products/tract-form/core/include/tf/modulation.h) (301 lines), [tf/params.h:225](../products/tract-form/core/include/tf/params.h#L225), [tf/modulation.h:179](../products/tract-form/core/include/tf/modulation.h#L179); compare [hba/core/modulation.h:157](../modules/core/include/hba/core/modulation.h#L157)
- It copies about a dozen helpers (`applyModulation`, `ModRoute`, `modSums`, `modulated` and others) and redeclares `enum class ModScale`. The copies have drifted: the shared `applyModulation` returns early with `if (sum == 0.0)`, Tract Form's does not.
- Fix: alias to `hba::core` as Torus Glide does ([tg/modulation.h:86](../products/torus-glide/core/include/tg/modulation.h#L86)). Accept up to one ulp of change on unmodulated octave-scale values.

**94. Continuum and Bench share DSP laws, an audition synth and lane ranges by copy.**
- Where: [cn/dsp_law.h:44-150](../products/continuum/core/include/cn/dsp_law.h#L44-L150), [bn/dsp_law.h](../products/bench/core/include/bn/dsp_law.h), [continuum engine.cpp:88-264](../products/continuum/engine/src/engine.cpp#L88-L264), [bench engine.cpp:380](../products/bench/engine/src/engine.cpp#L380), [cn/params.h:325-327](../products/continuum/core/include/cn/params.h#L325-L327), [bn/params.h:442-444](../products/bench/core/include/bn/params.h#L442-L444)
- Both `dsp_law.h` files repeat `TiltCoefs`, `TiltState`, `tiltResponse`, `postFilterResponse`, `postChainMagDb`, the `svf*` helpers and `lr4*Mag`. `AuditionSynth` is copied in both engines. Both `params.h` hard-code the lane speed and swing ranges (`0.25f, 4.0f` / `0.50f, 0.75f`), where Lineage uses `hba::dsp::kLaneSpeedMin` and its siblings.
- Fix: move the tilt/SVF/LR4 magnitude laws and the audition synth into `modules/dsp` (or `plugin-host`), and use the `hba::dsp` lane constants. The values are identical, so recall is unchanged.

**95. Datum and Strike Body copy the host preset menu.**
- Where: [datum PluginEditor.cpp:42](../products/datum/plugin/src/PluginEditor.cpp#L42), [strike-body PluginEditor.cpp:34](../products/strike-body/plugin/src/PluginEditor.cpp#L34), [plugin_editor.h:182](../modules/plugin-host/include/hba/host/plugin_editor.h#L182)
- `openDatumPresetMenu` and `openStrikePresetMenu` repeat `StudioPluginEditor::openPresetMenu` line for line, then add "Start from" and "Mutate".
- Fix: give the base menu a hook to add items and handle their selection.

**96. Datum keeps its starting-point labels twice, and both drums have their own render worker.**
- Where: [datum PluginEditor.cpp:14](../products/datum/plugin/src/PluginEditor.cpp#L14), [datum PluginModel.cpp:223-310](../products/datum/plugin/src/PluginModel.cpp#L223-L310), [sb/archetypes.h](../products/strike-body/core/include/sb/archetypes.h); [datum PluginModel.cpp:89](../products/datum/plugin/src/PluginModel.cpp#L89), [strike-body PluginModel.cpp:61](../products/strike-body/plugin/src/PluginModel.cpp#L61)
- Datum names its starting points in `kStartingPoints` and again in `applyArchetype`'s switch; Strike Body keeps them once, in `core/archetypes.h`. Datum's `hitLoop` and Strike Body's `anatomyLoop` are the same render-the-latest-request worker, except that Strike Body's rests between renders.
- Fix: keep Datum's labels in one table, and share one worker.

**97. Pole Field and Torus Glide have largely parallel plugin layers.**
- Where: [pole-field plugin/src](../products/pole-field/plugin/src), [torus-glide plugin/src](../products/torus-glide/plugin/src)
- `PluginModel.cpp` (about 290 of 365/390 lines differ) and `kit_model.cpp` (about 281 of 450/501) run in parallel, and `Telemetry.h`, `Parameters.cpp` and `Presets.cpp` are near-identical across products.
- Fix: extract the common parts as the next product needs them.

**98. Every product forwards its editor to the host by hand.**
- Where: each product's `ui/src/editor.cpp` (about 13 files)
- Each repeats the same four `DesignRect` constants and the host-forwarding methods (`attach`, `detach`, `setSize`, `eventFd`, `renderToPng`). `studio_editor.h`, which was meant for this, was deleted in this change because no product used it.
- Fix: adopt a kit-level forwarding base, or accept the copies.

**99. The studio has two tanh soft clippers.**
- Where: [svf.h:87](../modules/dsp/include/hba/dsp/svf.h#L87), [limiter.h:22](../modules/dsp/include/hba/dsp/limiter.h#L22)
- `softS1Limit` (used by bench, torus-glide, pole-field, lineage, valence, and inside character.h, spice_drive.h, freq_shift.h and svf.h) and `softClip` match for finite input. They differ for NaN input (`softS1Limit` returns NaN, `softClip` 0) and for a ceiling at or below 1e-6 (`softS1Limit` passes x through).
- Fix: merge them if those two cases may change; it touches many audio paths.

**100. Datum and Ligature compute one-pole coefficients by hand.**
- Where: [datum engine.cpp:703](../products/datum/engine/src/engine.cpp#L703), [:819](../products/datum/engine/src/engine.cpp#L819), [:1154](../products/datum/engine/src/engine.cpp#L1154), [sketch_synth.h:246](../products/ligature/engine/src/sketch_synth.h#L246); shared [control.h:24](../modules/dsp/include/hba/dsp/control.h#L24)
- They write `1 - exp(-1/(tau*fs))` where `hba::dsp::onePoleCoef(tau, 1/fs)` exists. The grouping of the division differs, so the last bit can change and bit-exact reference tests could break.
- Fix: switch, and re-baseline any bit-exact tests.

**101. Products keep their own smoother, `hzToMidi` and `toDb`.**
- Where: [valence engine.cpp:80](../products/valence/engine/src/engine.cpp#L80), [torus-glide played.h:177](../products/torus-glide/ui/src/played.h#L177), [prism-vein pictures.h:25](../products/prism-vein/ui/src/pictures.h#L25), [torus-glide deck.cpp:51](../products/torus-glide/ui/src/deck.cpp#L51), [datum deck.cpp:56](../products/datum/ui/src/deck.cpp#L56), [datum hit_view.cpp:41](../products/datum/ui/src/hit_view.cpp#L41)
- Valence's `Smoother` starts from 0, whereas `hba::dsp::Smoother` jumps to the first value it sees. Torus Glide's `hzToMidi` floors at 1e-3, `pitch.h` at 1e-6. The four `toDb` helpers floor at 1e-9; the shared `gainToDb` floors at 1e-30 and `probe::toDb` at 1e-12. Each switch changes a start-up ramp or what a meter reads at silence.
- Fix: switch where the difference is acceptable, one product at a time.

**102. Note naming is still implemented three times, and the kit's copy misnames very low notes.** (fixed)
- Fixed: `value_text` and the kit go through `note_name.h`, `hzToMidi` and `midiToHz`, and `kNoteNames` is gone. Names are unchanged for MIDI 0–127, except 286 float frequencies within 3e-6 of a semitone of a halfway point, where the old single-precision maths picked the wrong neighbour. Below MIDI 0 the kit now reads B-2 for MIDI -1. Tested.

**103. Two render tools have their own WAV reader.**
- Where: [pv_render.cpp:36](../products/prism-vein/tools/pv_render.cpp#L36), [continuum render.cpp:42](../products/continuum/tools/render.cpp#L42)
- `hba_core` has only a writer (`wav.h`).
- Fix: add a shared `readWav` to `wav.h` and use it in both.

**104. Ligature's triple buffer resembles the shared sample exchange.**
- Where: [triple_buffer.h](../products/ligature/engine/include/lg/triple_buffer.h), [sample_exchange.h](../modules/dsp/include/hba/dsp/sample_exchange.h)
- `lg::TripleBuffer` is close to `hba::dsp::SampleExchange`.
- Fix: check whether `SampleExchange` covers Ligature's use (see item 57) and switch if it does.

**105. Valence's route map is a more exact `MapTable`.**
- Where: [route_map.h](../products/valence/core/include/vl/route_map.h), [curve.h:243](../modules/dsp/include/hba/dsp/curve.h#L243)
- Valence's `RouteMap`, used by its engine, does what `hba::dsp::MapTable` does, more exactly.
- Fix: consider moving `RouteMap` into `modules/dsp` and measuring whether the other products should use it.

## Docs and skills

**106. Two skills' descriptions don't name Continuum or Bench.** (fixed)
- Fixed: Both descriptions name Continuum and Bench, and the macros skill covers effects.

**107. The porting guide's tier table has no Continuum or Bench.** (owner's call)
- Where: [porting.md:9-13](../.claude/skills/hba-plugin-editor/references/porting.md#L9-L13)
- The founder set the tiers on 2026-11-30, before both products existed.
- Fix: place Continuum and Bench in the table.

**108. The verify guide gives the instrument `auval` type for every product.** (fixed)
- Fixed: The guide gives `aumu`, `aumf` and `aumi`, and how to read the type from the built component as `release.yml` does.

**109. The showcase-clips guide cites Prism Vein names that no longer exist.** (fixed)
- Fixed: The history is kept and the current rule restated: Color about 0.5–0.7, chords from the preset's four slots or held MIDI.

**110. Tract Form's design spec describes the editor from before the kit.**
- Where: [2026-11-15-tract-form-design.md:359-399](../products/tract-form/docs/superpowers/specs/2026-11-15-tract-form-design.md#L359-L399); compare [editor.h:20-24](../products/tract-form/ui/include/tf/ui/editor.h#L20-L24)
- It says "Default 1280×762 logical pixels, minimum 960×572"; the code is 1280×800 and 960×600. It also describes one screen with no tabs, a seven-column graph, an "Interim" Movement panel, a Voice bar, macros in the top bar, and a `setCustomModCurve` that no longer exists.
- Fix: rewrite the Interface section to match the kit editor.

## Found while fixing

**111. Valence's right-click menu on Filter 1's response opened at about half the click position in the off-screen editor.**
- Where: Valence's UI harness: a right-click at (700, 585) opened the menu at (350, 295).
- Not checked in a host. It looks like a display-scale mismatch in the kit's menu placement or in the off-screen harness.
- Fix: check it in a host on a Retina display, then fix where the scale is lost.

**112. Continuum's automatic Sculpt step does not check for cancel.**
- Where: `sculptStereoPhrase` in [continuum engine.cpp](../products/continuum/engine/src/engine.cpp)
- Since item 15, closing the plug-in during an export waits for its render. Every render checks `RenderCancel` except this step, which runs to its end (at worst 8 bars at 40 BPM and 192 kHz).
- Fix: pass the cancel check into `sculptStereoPhrase`, so closing during it returns sooner.
