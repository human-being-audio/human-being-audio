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

**23. Some visible copy is hard-coded where the catalogue could supply it.** (fixed)
- Where: `web/app/Hero.jsx` (now `web/app/hero.tsx`), `web/app/page.jsx` (now `web/app/page.tsx`)
- The hero says "three free to download"; that is correct today but not derived from `tier`. The bundle section prices every paid plugin as `priceOf(PAID_SLUGS[0])`; all ten are 19 today, but no test requires the paid prices to be equal.
- Fix: derive the free count from `studio.json`, and either test that paid prices are equal or word the bundle copy per product.
- Fixed: The hero counts the free plugins from `studio.json`'s tiers. The hero, the pricing section and the FAQ each quote `priceOf(PAID_SLUGS[0])` as what every paid plugin costs, so equal prices are an invariant of the copy: a store test now fails, naming each price, when they differ. The bundle's saving sums each plugin's own price and needs no such rule.

**24. Several website exports are used only in their own file or only by tests.** (fixed)
- Fixed: `STORE`, `STORE_PLATFORMS`, `BUCHLA_CELLS` and `prepareHiDpiCanvas` are no longer exported, and `dspMath.js` no longer re-exports `NUM_STAGES`. `EDITION_SLUGS` stays exported: its test is the only check of the site's edition rule, and no other export says which plug-ins an edition holds.

**25. `/api/releases` has no caller but an e2e test.** (fixed)
- Where: `web/app/api/releases/route.js` (deleted), [catalog.spec.ts:67](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/web/tests/browser/catalog.spec.ts#L67)
- `git grep 'api/releases'` finds only the test.
- Fix: keep and document it if it is meant to be a public API. Otherwise remove it and have the test compare against `readCatalog()`.
- Fixed: The owner chose to remove it. The route is gone, and the two e2e tests read `readReleasesForPage()`, the catalogue the pages render, to learn what the pages should show. The plug-in page test fails when GitHub's release list can't be read, as it did when the route answered 502.

**26. Polar's API version is pinned in two places.** (fixed)
- Fixed: `studio.json` holds it as `store.polarVersion`, which `checkout.mjs` and `store.py` both read. Each side's test checks that its `Polar-Version` header is the catalogue's value.

**27. Four press screenshots show the editors from before the kit.** (owner's call)
- Where: [datum-interface.png](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/press/screenshots/datum-interface.png), [strike-body-interface.png](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/strike-body/press/screenshots/strike-body-interface.png), [pole-field-interface.png](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/pole-field/press/screenshots/pole-field-interface.png), [torus-glide-interface.png](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/torus-glide/press/screenshots/torus-glide-interface.png)
- Nothing in the repository references them: `web/lib/productImages.mjs` imports only Bench's and Ligature's, and no README links these four.
- Fix: re-shoot them on the kit editors, or delete them.

## Release and factory

**28. Ligature Link is built but never packaged.** (fixed)
- Where: [plugin/CMakeLists.txt:68-70](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/ligature/plugin/CMakeLists.txt#L68-L70), [ligature README.md:47](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/ligature/README.md#L47); packagers [macos-components.sh](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/release/macos-components.sh), [windows.nsi](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/release/windows.nsi), [linux.sh](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/release/linux.sh), [windows-bundle.nsi](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/release/windows-bundle.nsi), [release.yml](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/.github/workflows/release.yml)
- Fixed: Packaged as a companion plug-in via `studio.json` `companions.LigatureLink`, `hba_companion`, `release.py`, `release.yml`, `bundle.yml`, and `factory/release/fixtures/ligature-link.vststate`.

**29. The macOS packager hard-codes which products take audio input.** (fixed)
- Fixed: the standalone's audio-input entitlement now follows its Info.plist alone, as Continuum's and Bench's already did. A test checks that the packager names no product for it and that every effect, and no instrument, sets `MICROPHONE_PERMISSION_ENABLED`, which is what writes that key.

**30. The single-product Windows installer lags the bundle installer.** (fixed)
- Fixed: The uninstaller removes the empty publisher folder, and the `MessageBox` has `/SD IDOK`.

**31. Old Livecut copies are removed only on macOS.** (owner's call)
- Where: [preinstall](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/packaging/macos/scripts/preinstall), [windows.nsi](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/release/windows.nsi), [linux.sh](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/release/linux.sh)
- The macOS preinstall removes Livecut 0.x copies (`com.seandearnaley.livecut`), which share plug-in IDs, so hosts would otherwise list the plug-in twice. The Windows and Linux installers have nothing equivalent, though Livecut's 0.5.0 and 0.7.0 release notes mention Windows.
- Fix: decide whether Windows needs the same cleanup.

**32. The showcase product list is kept in four places.** (fixed)
- Where: [build_showcase.py:28-37](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/showcase/build_showcase.py#L28-L37), [native.py:42](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/quality/native.py#L42), [showcase CMakeLists.txt:15-22](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/showcase/CMakeLists.txt#L15-L22), [render_showcase.cpp:27-73](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/showcase/render_showcase.cpp#L27-L73), [clips_livecut.cpp:37-39](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/showcase/clips_livecut.cpp#L37-L39)
- `render_showcase.cpp` itself lists the products twice (the `renderProduct` lambda and the all-products list), and `test_native.py` checks only three of the lists. `renderLivecutClips` takes no repository root and finds its presets through `__FILE__`; the other seven take `repoRoot`.
- Fix: one `{slug, fn}` table in `render_showcase.cpp`, one list imported by the Python side, and `repoRoot` passed to the Livecut renderer.
- Fixed: `render_showcase.cpp` renders from one `{slug, fn}` table, `build_showcase.py` imports native.py's `SHOWCASE_PRODUCTS`, and the Livecut renderer takes `repoRoot`. `test_native.py` now checks the table and the CMakeLists.txt against that list. The CMakeLists.txt still names the products itself, since CMake can't read Python.

**33. The release qualification steps are copied between workflows.** (fixed)
- Where: [windows-test.ps1:6-16](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/release/windows-test.ps1#L6-L16) and [windows-bundle-test.ps1:32-42](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/release/windows-bundle-test.ps1#L32-L42); [release.yml:169-179](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/.github/workflows/release.yml#L169-L179) and [macos-bundle-test.sh:54-61](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/release/macos-bundle-test.sh#L54-L61); [release.yml:226-232](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/.github/workflows/release.yml#L226-L232) and [bundle.yml:355-366](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/.github/workflows/bundle.yml#L355-L366)
- `Test-Signature` and `Invoke-Installer`, the auval/standalone/pluginval block, and the Linux install-and-verify steps each exist twice.
- Fix: shared helper scripts that both callers run.
- Fixed: `windows-common.ps1` holds `Test-Signature` and `Invoke-Installer`, which both Windows tests dot-source. `validate-installed.sh` runs an installed plug-in through auval (macOS), the standalone check and pluginval, for `release.yml` on macOS and Ubuntu and for the first plug-in of the macOS and Ubuntu bundle tests. These steps run only in a release, so no pull request runs them: the bash and YAML are syntax-checked, and the new script was run against stub tools on both of its branches.

**34. Small leftovers in `factory/release`.** (fixed)
- Fixed: `bundle.paid()` is gone and its callers call `release.edition_products`. The README says the choices fixture is a partial capture, 9 plug-ins without Bench. `Polar.upload` reads the installer one part at a time and hashes each part once, and `upload_once` hashes it a part at a time too; tests check that Polar is sent the same parts and checksums as before and that no read asks for more than a part.

## CI

**35. `MACOS_LONGEST_FIRST` has no rank for Continuum or Bench.** (fixed)
- Where: [native.py:63-66](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/factory/quality/native.py#L63-L66); already open in [ci-audit-2026-11-30.md](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/docs/ci-audit-2026-11-30.md) row 15
- The tuple lists 10 products. Unranked products start first by design.
- Fix: let the weekly CI-health task rank both from measured timings.
- Fixed: `ci_health.py` over 14 days of runs measured Continuum at 15.5 min and Bench at 9.3, the two longest, and the rest had drifted too (Ligature fell from third to seventh). All twelve now follow those medians.

**36. A new product never gets a ccache saved on `main`.** (fixed)
- Fixed: the Ubuntu, RTSan, Windows and macOS lanes fall back to any product's cache of their lane (`ccache-ubuntu-` after `ccache-ubuntu-<product>-`, and so on). With `CCACHE_BASEDIR` and `CCACHE_NOHASHDIR` set, a new product's Visage, FreeType and shared-module objects can hit. Pushes of `products/**` still save no cache on `main`, so a new product's own objects are cached from its first refresh.

**37. Tool settings files still start the full matrix.** (fixed)
- Fixed: `.clang-format` and `.clang-format-ignore` start only the format job, and `.clang-tidy` only the Ubuntu job, for every product, whose clang-tidy check then reads every translation unit. Tested. `MACOS_LONGEST_FIRST` stays in `native.py`, so a weekly re-ranking PR still runs the full matrix.

**38. Livecut's RTSan tag list has drifted: 61 of 530 test cases never run under RTSan.** (fixed)
- Fixed: Livecut's RTSan suite is now an exclusion filter, `~[core]~[presets]~[timing]`: 525 cases run, up from 470.

**39. The Actions cache is full again.** (fixed)
- Fixed: after every push to `main` that saves caches, a `cache-sweep` job (`actions: write`) runs `ci_health.py --caches-only --delete-dead-caches`, so superseded entries go as soon as newer ones are saved, not at the weekly check. Run without deleting on 2026-12-03, the sweep found 16 dead entries (3.7 GB). It first runs on `main` after this merges.

**40. `bundle.yml` also pins the Windows toolchain.** (fixed)
- Where: [bundle.yml:131](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/.github/workflows/bundle.yml#L131), [bundle.yml:136](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/.github/workflows/bundle.yml#L136); the owner decision in [ci-audit-2026-11-30.md](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/docs/ci-audit-2026-11-30.md) names only `native.yml`, `livecut.yml` and `release.yml`
- `key: llvm-win64-23.1.6` and `key: ccache-win64-4.14.3` appear here too. Bundle's payload jobs run the release tag's `cmake/windows-release.ps1`, so after a bump the cache key (read from `main`) and the installer pins (read from the tag) disagree. The cache hits, never re-saves, and every run reinstalls the 1.1 GB LLVM package.
- Fix: include `bundle.yml` in the bump. Optionally key on `hashFiles('cmake/windows-release.ps1')` so there are no literal versions to keep in step.
- Fixed: Every workflow names its LLVM and ccache caches by the versions `cmake/windows-release.ps1` pins, and a repo rule fails a workflow that spells one. Bundle's payload jobs read them from the release tag's own script (`-Pins`, or the download file names of a script older than that), so the key always matches what that tag installs.

**41. The universal macOS release ccache key ignores the macOS Visage patch.** (fixed)
- Fixed: The key also hashes `cmake/patches/macos/**`.

**42. The dead-cache check recognises only keys that end in a commit SHA.** (fixed)
- Fixed: `dead_caches` also flags an older `node-cache-`, `cpm-plugin-v3-<os>-`, `pluginval-<os>-` or `macos-ccache-tool-` entry when a newer one of the same family is on the same ref. A family is everything before the content hash, so an entry for another platform, architecture or runner image is never counted as superseded. Tested.

**43. Only Livecut compiles its plugin sources with `-Werror=function-effects`.** (checked)
- Where: [livecut-redux CMakeLists.txt:153-158](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/CMakeLists.txt#L153-L158), [StudioHelpers.cmake:16-40](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/cmake/StudioHelpers.cmake#L16-L40), [cutline CMakeLists.txt:12-13](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/cutline/CMakeLists.txt#L12-L13)
- `hba_require_nonblocking` checks the engines. Livecut adds the flag to its own plugin sources, which hold `processBlock`; Cutline's `plugin/src` and the other products' plugin sources get no such check. Livecut also defines its plugin and tests inline (sources under `src/`), not through `hba_product_plugin`/`hba_product_tests`.
- Fix: decide whether `hba_product_plugin` should apply the check to every product, then move Livecut onto the shared helpers.
- Checked: Clang's effect analysis checks only functions marked `HBA_NONBLOCKING`, and no other product marks one in its plugin sources (none in any `plugin/src`). Livecut's flag earns its keep because its processor implements the engine's callbacks (`discontinuity`, `barStarted`, `processOutput` and others), which the engine calls from its marked code. Elsewhere `processBlock` is unmarked, and marking it would flag every JUCE call it makes (`MidiBuffer`, the play head, `AudioBuffer`), none of which JUCE marks. So applying the flag studio-wide would check nothing until products mark their own audio-thread helpers; whether to, and moving Livecut onto `hba_product_plugin`, stay for the owner.

**44. Three products recompile the shared DSP tests.** (fixed)
- Where: [tract-form tests/engine/CMakeLists.txt:2-4](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/tract-form/tests/engine/CMakeLists.txt#L2-L4), [pole-field tests/CMakeLists.txt:10-13](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/pole-field/tests/CMakeLists.txt#L10-L13), [cutline tests/CMakeLists.txt:18-19](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/cutline/tests/CMakeLists.txt#L18-L19)
- They build `modules/dsp/tests/` (Gain, Adaa, Curve, DspModules) again, which the modules job already builds.
- Fix: drop them from the product test lists, unless running them in each product's build is deliberate.
- Fixed: Partly deliberate: the modules job builds them only on Linux, so a product build is where they meet macOS, Windows and RealtimeSanitizer. Pole Field, which runs all four (its RTSan suite takes the `[engine]` cases), keeps them, with a comment saying why. Tract Form, Cutline and Livecut (which had `GainTests.cpp` too) drop their partial copies.

**45. Eight products re-check `<NS>_BUILD_TESTS` inside `tests/`.** (fixed)
- Fixed: The guard and its `endif()` are gone from the eight `tests/CMakeLists.txt`, whose bodies move out one indent. Each of the eight adds `tests/` only through `hba_product_tests`, which checks the option, and registers the same tests as before.

## Versions and release notes

All items in this section are the owner's call: they set version numbers and what the next release notes say. `release.py` takes the version from `project()` and the notes from `docs/releases/<version>.md`.

**46. Prism Vein would ship a breaking release as 1.1.0 with wrong notes.** (fixed)
- Where: [prism-vein CMakeLists.txt:5](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/prism-vein/CMakeLists.txt#L5), [1.1.0.md](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/prism-vein/docs/releases/1.1.0.md)
- Fixed: `1.1.0.md` was updated to describe the new 28-preset bank and v1 migration behaviour, and `1.2.0` has since shipped.

**47. Livecut Redux is 2.1.0 in CMake but "3" in its code.** (owner's call)
- Where: [livecut-redux CMakeLists.txt:5](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/CMakeLists.txt#L5), [2.1.0.md](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/docs/releases/2.1.0.md), [preset.cpp:109-113](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/core/src/preset.cpp#L109-L113), [PluginProcessor.cpp:18](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/PluginProcessor.cpp#L18), [PluginProcessor.cpp:1117](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/PluginProcessor.cpp#L1117)
- There is no v2.1.0 tag; the last is `livecut-redux/v2.0.4`. The code refuses "not a Livecut Redux 3 preset (one from 2.1 or earlier …)" and says "Saved before 3.0", and the website's alt text says "Livecut Redux 3.0" (item 51).
- Fix: bump to 3.0.0 and fold `2.1.0.md` into `3.0.0.md`.

**48. Cutline's kit editor landed after v3.0.4 with no bump and no notes.** (fixed)
- Where: [cutline CMakeLists.txt:5](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/cutline/CMakeLists.txt#L5), [docs/releases](https://github.com/human-being-audio/human-being-audio/tree/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/cutline/docs/releases)
- Fixed: Cutline moved to 3.1.0 (with `3.1.0.md` covering the kit editor) and is now at 3.2.0.

**49. Pole Field, Datum and Torus Glide versions contradict their own code.** (partly fixed; Datum and Torus Glide remain owner's call)
- Where: [datum CMakeLists.txt:5](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/CMakeLists.txt#L5), [datum PluginProcessor.cpp](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/plugin/src/PluginProcessor.cpp), [StateStore.cpp](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/plugin/src/StateStore.cpp); [torus-glide CMakeLists.txt:5](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/torus-glide/CMakeLists.txt#L5), [torus-glide PluginProcessor.cpp](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/torus-glide/plugin/src/PluginProcessor.cpp)
- Pole Field's README no longer says "Pole Field 2". Datum (1.1.0) still converts "A Datum 1.x session" to "2.0's meaning", and Torus Glide (2.1.0) still comments that sessions from "2.1 and earlier are not converted".
- Fix: align versions and comments on the next release.

**50. Tract Form, Valence and Ligature notes don't describe their kit editors.** (fixed)
- Where: [tract-form CMakeLists.txt:5](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/tract-form/CMakeLists.txt#L5), [valence 2.0.0.md](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/valence/docs/releases/2.0.0.md), [ligature 2.1.0.md](https://github.com/human-being-audio/human-being-audio/blob/e0f9840d39bab4168c2ce938f627078e1410937a/products/ligature/docs/releases/2.1.0.md)
- Fixed: Tract Form is at 3.0.0, Valence `2.0.0.md` documents the 16-slot / 17-source / 51-destination matrix, and Ligature `2.1.0.md` covers the kit editor and Ligature Link.

**51. The website's alt text names versions that aren't released.** (partly fixed; Lineage remains owner's call)
- Where: [catalog.ts](../web/lib/catalog.ts)
- "Livecut Redux 3.0's stage" was removed from `web/lib/catalog.ts`; "Lineage 2.0" remains while CMake is 2.0.0 and the latest published release tag is earlier.
- Fix: remove version numbers from alt text, or keep them in step with releases.

## Products

### Tract Form

**52. Four Tract Form engine tests can never fail CI.** (fixed)
- Where: [HarmonicTests.cpp:208](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/tract-form/tests/engine/HarmonicTests.cpp#L208), [HarmonicTests.cpp:257](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/tract-form/tests/engine/HarmonicTests.cpp#L257), [HarmonicTests.cpp:379](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/tract-form/tests/engine/HarmonicTests.cpp#L379), [EngineTests.cpp:318](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/tract-form/tests/engine/EngineTests.cpp#L318)
- They are tagged `[!mayfail]`, and their comments admit the checks miss (for example by +4.8 / +6.7 dB at HarmonicTests.cpp:208).
- Fix: assert the measured values with tolerances, or move them into the `tf-render` metrics.
- Fixed: None is `[!mayfail]` any more. Each spec target is now a `CHECK_NOFAIL`, still reported but never fatal, and a hard `CHECK` holds today's measurement a little past where it is: Weight's octave +7.2 dB (held to 8.5), off-harmonic noise -4.5 dB (held to -3), Fit's crest range 0.96 dB (held to 0.6) and C1's mono low end -55.8 dB (held to -54). The comments carry the new figures.

**53. Tract Form's and Cutline's test fakes are compiled into the shipping plugin.** (fixed)
- Fixed: Each fake moved to `ui/tools/` in a harness library (`tf_ui_harness`, `cl_ui_harness`, like Ligature's `lg_ui_harness`) that the snapshot tool and UI tests link and the plugin does not; Cutline's `CL_PATTERNS_DIR`/`CL_FILLS_DIR` moved with it.

**54. Tract Form's preset fingerprint trusts a route map's stored count.** (fixed)
- Fixed: The loop clamps the count to `kMaxMapPoints`. Defensive only: preset JSON already refuses maps over 16 points, so there is no test.

### Ligature

**55. Ligature's `PluginModel` hard-codes the preset-name property.** (fixed)
- Fixed: `kPresetNameProp` is a public static member of `PluginProcessor` (as Prism Vein's `kStateVersionId` is), and the model's preset save writes through it.

**56. Ligature's `processBlock` can grow the host's MIDI buffer on the audio thread.** (checked)
- Where: [PluginProcessor.cpp:200](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/ligature/plugin/src/PluginProcessor.cpp#L200), [PluginProcessor.cpp:236](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/ligature/plugin/src/PluginProcessor.cpp#L236), [PluginProcessor.cpp:298](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/ligature/plugin/src/PluginProcessor.cpp#L298)
- It adds events to the host's `MidiBuffer` without `ensureSize`, which can allocate. Its own `bypassMidi_` is pre-sized (line 27). Other products do the same.
- Fix: decide on a studio rule (reserve in `prepareToPlay`, or accept host-owned growth) and apply it everywhere.
- Checked: JUCE's wrappers reserve the host's buffer before the first block (2048 bytes for VST3, AU, AUv3 and AAX; 8192 for LV2), and `clear()` keeps that storage. A three-byte event takes nine bytes, so a block allocates only past about 227 events, and then only up to a new high-water mark that the buffer keeps. A chord, an arpeggio step or a bar of drums stays far below that. The worst cases go past it: Ligature's 1024 engine events, or its release of every note that passed through while bypassed; Cutline's 256 events plus its releases; Torus Glide's 256 events per 1024-sample slice. A plug-in cannot reserve the host's buffer from `prepareToPlay`, and JUCE does not expose a buffer's capacity. Swapping in a pre-sized buffer only hands the host's smaller storage back for the next block. So the choice stays for the owner: cap a block's output at the wrapper's 2048 bytes and carry the rest to the next block, or accept growth to a high-water mark, which happens a few times per instance at most.

**57. Ligature's triple buffer may get two producers.** (fixed)
- Where: [triple_buffer.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/ligature/engine/include/lg/triple_buffer.h)
- `setStateInformation` and `songChanged` may run off the message thread while the timer publishes the `TripleBuffer`, which expects a single producer. This is speculative and unconfirmed.
- Fix: confirm which threads publish; if more than one can, serialise them.
- Fixed: Confirmed: the timer (a follower mirroring its leader, or a leader draining remote edits) and a host restoring on another thread could both publish, and both changed the document. `setStateInformation` still replaces the state tree at once, but off the message thread it leaves the song for the timer, whose next tick loads it before anything else. Tested from a background thread.

### Valence

**58. 31 of Valence's 34 UI scripts cannot fail.** (fixed)
- Fixed: Valence's 25 screenshot and timing sessions moved to `tests/ui/sessions/`, outside the ctest glob. Of the 9 left, t1, t4, t8, lb, mc and m3 now `expect` measured values (t4's envelope steps were dragging the filter response; they now drag the envelope amount), and graph, motion and responses already did. Tract Form's three scripts and Ligature's `pages.txt` stay in ctest as smoke runs: they walk every page and fail only if the editor crashes.

**59. Valence keeps an old `userCurves` layer under the kit's shapes.** (fixed)
- Fixed: The plugin's model and the snapshot harness override the kit's `userShapes`/`setUserShapes` directly, as Tract Form does; Valence's `final` forwarders and its `userCurves`/`setUserCurves` are gone.

**60. Valence saves user presets through a file chooser and ignores write failures.** (fixed)
- Fixed: Valence saves through the same name dialog as Tract Form, via `Presets::save(name)`, which refuses an empty name and returns false on a failed write. As in Tract Form and Ligature, a failure is not shown to the user.

**61. Valence's WAV import changes parameters without a gesture or undo step.** (fixed)
- Fixed: The import's two parameter changes are wrapped in gestures, and a dropped file goes through `PluginModel::importUserWav`, which records one undo step if the import changed a parameter. Tested. The WAV itself is still not in the snapshot, so replacing one user table with another on the User WAV bank cannot be undone back to the old table.

**62. Valence's brand folder is incomplete.** (owner's call)
- Where: [valence brand/](https://github.com/human-being-audio/human-being-audio/tree/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/valence/brand)
- It has only `icon-1024.png` and two SVGs: no `build.py`, tile, `.icns` or press kit. Tract Form and Ligature have full kits.
- Fix: build the rest of the kit.

### Pole Field

**63. Pole Field's input snapshot drains the meter's queue.** (fixed)
- Fixed: `snapshotInput` keeps the peaks it drains, and the meter's next `update` takes them. Tested.

**64. Whether Pole Field allows modal loops depends on whether tests are built.** (fixed)
- Fixed: Pole Field, Cutline and Prism Vein set `JUCE_MODAL_LOOPS_PERMITTED=0`. The release preset builds tests, so their shipped binaries had modal loops on. Pole Field's and Cutline's Mac About tests did need a modal loop; they now run the main run loop, as Tract Form's identical test does. Ligature, the last, does the same for both its targets; its tests need no modal loop.

**65. Pole Field keeps its own copy of Tract Form's install script.** (fixed)
- Fixed: Pole Field's copy is deleted. Only its README used it; the README now installs by configuring with `-DPF_INSTALL_PLUGIN=ON`. Tract Form keeps its script.

### Datum

**66. Datum saves its routes and curves twice.** (fixed)
- Where: [StateStore.cpp:97-99](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/plugin/src/StateStore.cpp#L97-L99), [StateStore.cpp:105-113](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/plugin/src/StateStore.cpp#L105-L113)
- `writeToTree` writes them inside `DatumStateJson` (via `serializePreset`) and again in `DatumRoutesJson` and `DatumModCurvesJson`.
- Fix: keep one copy, after checking which one recall reads and what older sessions carry.
- Fixed: Recall read the routes and the modulators' curves only from their own properties, so `DatumStateJson` now holds just the kick's curves and the pattern (`serializeEnvelopesAndPattern`). The copy had been a hazard as well as waste: the bundle was read with the strict preset parser, so a session from a newer Datum with a route this version can't read would have lost its curves and pattern. `parseEnvelopesAndPattern` reads only those, from the new text or the whole preset older sessions kept there. The media skill's `preset2state` writes the same, and its notes no longer say to override parameters in the bundle, which recall never read. Tested both ways.

### Strike Body

**67. Strike Body still feeds the removed Transient Microscope.** (fixed)
- Where: [telemetry.h:18-23](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/strike-body/core/include/sb/telemetry.h#L18-L23), [engine.cpp:687-843](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/strike-body/engine/src/engine.cpp#L687-L843), [PluginProcessor.cpp:33-50](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/strike-body/plugin/src/PluginProcessor.cpp#L33-L50), [PluginProcessor.cpp:198](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/strike-body/plugin/src/PluginProcessor.cpp#L198)
- The engine fills the scope arrays through three scope delay lines and publishes them every block. `seedPreviewTelemetry` renders a whole Engine at construction and on every `setStateInformation` "so the 40 ms Transient Microscope is alive on open". The UI reads only `phaseLockPct` and `modeEnergy`.
- Fix: keep `phaseLockPct` and `modeEnergy`; drop the scope capture and the seeding.
- Fixed: The four 256-point waves, `scopePeak`, `crestDb`, `kScopeSamples` and the three latency-matched scope delay lines are gone, along with `seedPreviewTelemetry` and its render of a whole Engine at construction and on every restore. The lock meter now reads the aligned layers directly over the hit's first 14 ms. Before and after, a probe hashed every factory preset's output at 44.1, 48 and 96 kHz, with blocks of 64 and 333, through four hits; all 132 hashes, lock readings and mode energies came out identical.

**68. Every parameter change cancels the export render in Strike Body and Torus Glide.** (fixed)
- Fixed: Neither `parameterChanged` invalidates the export any more. Each model keys what it rendered and, every editor frame, marks the export stale once what is set differs and has held for 150 ms, as Datum does. Strike Body keys on `anatomyKey`, Torus Glide on the preset fingerprint's hash. Tested: before, automation kept the render from ever finishing.

**69. Strike Body has no test that the editor shows the values that played.** (fixed)
- Where: [strike-body tests](https://github.com/human-being-audio/human-being-audio/tree/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/strike-body/tests); compare [datum PlayedTests.cpp](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/tests/ui/PlayedTests.cpp) and [torus-glide UiTruthTests.cpp](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/torus-glide/tests/ui/UiTruthTests.cpp)
- Fix: add a played-values truth test like Datum's.
- Fixed: `tests/ui/PlayedTests.cpp` (`sb_ui_tests`) strikes the harness's model, which runs the real engine, and checks that the next hit the editor draws at rest is the hit the engine plays: every hit-timed destination on all 22 factory presets, then every parameter with macro and Velocity routes and Punch, Tight, Metal and Smack in play. Skipping the performance moves in `restValues` makes it fail.

### Torus Glide

**70. Torus Glide's UI target doesn't list two of its headers.** (fixed)
- Fixed: `src/hotspot.h` and `src/position.h` are in `tg_ui`'s source list, in its alphabetical order.

### Livecut Redux

**71. Livecut's Capture and Save path is reachable only from tests.** (owner's call)
- Where: [CaptureService.h:16-23](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/CaptureService.h#L16-L23), [CaptureService.h:38](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/CaptureService.h#L38), [CaptureService.cpp:106](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/CaptureService.cpp#L106), [PluginModel.cpp:203](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/PluginModel.cpp#L203)
- `requestCapture`, `requestSave`, `statusText` and `isBusy` are called only from `tests/CaptureTests.cpp`; the kit editor uses only `hasPhraseReady` and `prepareDragWav`. `juce::ThreadPool worker { 1 }` makes one thread per plugin instance for those four functions alone. `captured()` is set only by `requestCapture`, so in the shipping plugin it is always null, and the comment "Like Save, Drag exports the phrase Capture froze" is out of date.
- Fix: remove the Capture/Save path, the thread pool and their tests, unless the editor is meant to get them back.

**72. Most of Livecut's pad programs serve only tests and research.** (owner's call)
- Where: [PadPrograms.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/engine/PadPrograms.h), [PadPrograms.cpp](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/engine/PadPrograms.cpp) (208 lines), [PluginProcessor.cpp:723](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/PluginProcessor.cpp#L723), [research/gain/render.cpp:24](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/research/gain/render.cpp#L24)
- The plugin uses only `PadProgram::cut`. `mapPad`, `padCaptions`, `padZone`, `sameDiscreteState` and PadGate's program switching (`pending`, `programChanged`, `alwaysEngaged=false`) are reached from `tests/engine/PadProgramsTests.cpp` (808 lines), `EngineSettingsTests.cpp`, `FractureIntegrationTests.cpp`, `ImpactEffectsTests.cpp`, and `research/gain/render.cpp`, which calls `mapPad(PadProgram::rush, …)` and which CI builds (`tools/migrate_presets.py` has already been removed).
- Fix: cut PadProgram down to what the processor and research/gain use, and remove the dead tests.

**73. Livecut stores display state that nothing reads.** (fixed)
- Fixed: The seven fields are gone with their stores (`spectralAvailability`'s ran once a sample in the spectral path), and so are the four `DisplaySnapshot` fields that only fed them.

### Cutline

**74. Cutline's telemetry fills fields the UI never reads.** (fixed)
- Fixed: The six fields are gone with their stores, as are the engine's per-block activity mask and event count, which fed only them. `ExportState::rendering` is removed with its check, since `renderExport` writes the file on the message thread before it returns and no frame can draw it; a long WAV clip still holds the editor (9 s for sixteen bars at half rate and 20 BPM), which `OfflineWavWorker`, as in Datum, would fix at the cost of the drag rendering afresh.

**75. A Cutline matrix route change outside a matrix edit records no undo step.** (fixed)
- Fixed: `setModRoute` records its own undo step when no matrix edit is open; kit drags open one, so a drag is still one step. Tested.

**76. Cutline's snapshot tool exits 0 on a mistyped script path.** (fixed)
- Fixed: The tool returns 2 when it cannot open the script (ctest `ui.script.unreadable`), and the usage lists `--chord`.

### Lineage

**77. `ln-plugin-snapshot` is built but used by nothing.** (fixed)
- Fixed: Nothing in the repository (workflows, docs, skills, factory scripts) used it, so the target and its source are deleted.

### Continuum

**78. Continuum's preset constructor can reach `exporter` before it exists.** (fixed)
- Fixed: The `Presets` constructor no longer applies a preset; the processor applies the first one in its constructor body, once every member exists.

**79. Running Continuum's preset generator alone overwrites the audited macros.** (fixed)
- Fixed: The generator runs `assign_macros.py --rewrite` at the end, and `assign_macros.py` writes the 4-space JSON the bank uses, so generating reproduces all 36 committed presets byte for byte. Bench's scripts still write 2-space JSON, so Bench's generator does not reproduce its bank's layout.

## Shared modules

### visage-ui and plugin-host

**80. Three `TabRow` setters are never called.** (fixed)
- Fixed: `setRightAligned`, `setDots` and `setDotLevels` are deleted, with the dot drawing, the right-align offset and `contentWidth()`, which only the offset used.

**81. The X11 drag test covers a class no product uses.** (fixed)
- Where: [X11FileDragTests.cpp:31](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/visage-ui/tests/X11FileDragTests.cpp#L31), [ui/controls.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/visage-ui/include/hba/ui/controls.h), [datum tests/CMakeLists.txt:56-59](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/tests/CMakeLists.txt#L56-L59)
- The test drives `hba::ui::ActionButtonBase`, whose only user is this test; Datum builds it as `dt_x11_drag_tests`. The shipping drag-outs use `hba::kit::DragOut`.
- Fix: drive `hba::kit::DragOut` with Datum's fake model, then delete `ActionButtonBase`.
- Fixed: The test drives `hba::kit::DragOut`, the corner every product ships, through an empty model (the corner reads nothing from it), and `dt_x11_drag_tests` links the kit. `ActionButtonBase` is deleted. Linux-only, so CI's Ubuntu Datum job is its first run.

**82. Top-bar meters fall at different rates across products, and there are three dB converters.** (checked)
- Where: [kit top_bar.cpp:101-102](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/visage-ui/src/kit/top_bar.cpp#L101-L102), [ui/controls.h:28](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/visage-ui/include/hba/ui/controls.h#L28), [stereo_analysis.h:56](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/plugin-host/include/hba/host/stereo_analysis.h#L56), [gain.h:14](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/dsp/include/hba/dsp/gain.h#L14)
- Lineage, Pole Field and Tract Form feed the kit `TopBar` peaks that already fall at 30 dB/s (`updatePeakMeters`), and `TopBar` applies its own 36 dB/s fall on top. Bench and Continuum feed raw peaks. `hba::ui::linearToDb`, `StereoAnalyzerBase::linearToDb` and `hba::dsp::gainToDb` each convert to dB with different floors.
- Fix: choose one place for meter ballistics and one converter.
- Checked: The two falls do not stack. `TopBar` follows any input that falls slower than its own 36 dB/s, so Lineage, Pole Field and Tract Form show the analyser's 30 dB/s and the others 36 dB/s. Dropping the analyser's fall would leave Pole Field's own IN/OUT bars ([deck.cpp:901](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/pole-field/ui/src/deck.cpp#L901), [stage.cpp:766](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/pole-field/ui/src/stage.cpp#L766)), which read the same values, with no fall at all, so the fix moves those bars onto the kit's ballistics too. The two meter converters agree (-100 dB at or below 1e-5) except on infinite input; `gainToDb` is the DSP's, with no meter floor, and should stay apart. Which fall rate the studio uses is a visible choice, so it stays for the owner.

**83. The plugin-host targets don't declare what their headers include.** (fixed)
- Fixed: `hba_plugin_host_headers`, which `hba_plugin_host` links, now declares `hba_core`, `hba_dsp`, `hba_visage_ui`, `visage` and `hba_studio_ui`. JUCE stays with each product, which links its modules once, PRIVATE, so they compile into the shared code only.

**84. The shared curve-gesture code is tested only inside Tract Form.** (fixed)
- Fixed: The tests moved to [CurveEditTests.cpp](../modules/visage-ui/tests/CurveEditTests.cpp), and the modules build compiles them with `movement_edit.cpp`, which needs only `hba_dsp`, not Visage. A change to the gesture code now starts the modules CI job.

### dsp and core

**85. The modulation sum adds an out-of-range destination to the last one.** (fixed)
- Fixed: Such a route sends 0 and is left out of the sum. Tested.

**86. The frequency shifter's comment probably states the wrong transition band.** (fixed)
- Fixed: Measured, the 90° band does start at 20 Hz at every rate: hiir's 40 Hz transition straddles DC in the Hilbert pair. The comment now says so, names the 40/fs design and the measured image floor (−90 dB at 48 kHz, −69 dB at 384 kHz), and a test holds the 20 Hz edge.

**87. `writeMapJson` does not reject non-finite values.** (fixed)
- Fixed: Non-finite values are written as 0, as `writeCurveJson` does. Tested.

**88. Two small inefficiencies.** (fixed)
- Fixed: Both `up`s leave their scratch array unzeroed, since each stage reads only what it has just copied in; every factor's output is bit-identical. The favourites are read from the JSON node (`readNameList`).

## Duplicated code

**89. Nine products keep their own modulator engine.** (fixed; the rest kept)
- Where: [bn/modulators.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/bench/core/include/bn/modulators.h), [cn/modulators.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/continuum/core/include/cn/modulators.h), [ln/modulators.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/lineage/core/include/ln/modulators.h), and the copies in datum, livecut-redux, pole-field, prism-vein, torus-glide and tract-form
- Bench's, Continuum's and Lineage's are identical apart from the namespace and include paths. `modLeader`, `modLengthQuarters`, `modUsesFreeClock`, `modRateHz` and `modSend` have no callers in Continuum or Bench, and `modLeader` none in Lineage. The porting guide now says to lift the engine into `hba_dsp`.
- Fix: lift the shared modulator code into `hba_dsp`. Until then, delete the unused helpers from the Continuum and Bench copies.
- Partly fixed: Continuum's and Bench's copies no longer carry the five helpers nothing calls, and Lineage's no longer carries `modLeader`. The engine itself is the shared lane router (`lane_math.h`); what each product kept was reading its parameters into it, and that is now one function, `hba::dsp::laneConfigs`, which Bench, Continuum, Lineage, Tract Form, Pole Field and Conduit call with their own field layout. Pole Field's copy did not hold `feel` to the last feel, but `lane_math.h` holds it on every read, so nothing it plays changes. Torus Glide, Prism Vein and Livecut keep their readers: their parameters spell a switch `flag` rather than `on`, and Livecut's modulators have no follow or ratio. Each product still binds the lane functions (`modTime`, `modPhase`, its curves) to its own parameters.
- Kept, 2026-12-08: nothing that remains is a copy. The three readers left read a different layout (a `flag` switch; no follow or ratio in Livecut), and binding the lane functions to its own parameters is each product's part.

**90. The route and matrix stores are near-copies of one `StateMailbox` wrapper.** (fixed; the rest is the owner's call)
- Where: `plugin/src/Matrix.{h,cpp}` in bench, continuum, cutline, lineage, strike-body and tract-form; `RouteStore.{h,cpp}` in [livecut-redux](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/RouteStore.h), [pole-field](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/pole-field/plugin/src/RouteStore.h), [prism-vein](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/prism-vein/plugin/src/RouteStore.h) and [torus-glide](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/torus-glide/plugin/src/RouteStore.h); [cutline Matrix.cpp:21](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/cutline/plugin/src/Matrix.cpp#L21)
- The four `RouteStore`s are identical apart from the namespace. Cutline's `Matrix` is a variant that re-parses a newline-joined string on every `macroNames()` call.
- Fix: one `hba::host::RouteStore<Routes, Names>` beside the shared `CurveStore`. Lift Livecut's copy: it is GPL-3.0 like `modules/`, while the other three are AGPL-3.0.
- Partly fixed: `hba::host::RouteStore<Codec>` (`route_store.h`), lifted from Livecut's copy, replaces the four `RouteStore`s; each product keeps only a codec naming its types and its text functions. They were not quite identical: a session that carries no routes recalls none in Livecut but the product's default routes in Pole Field, Prism Vein and Torus Glide (their tests pin it). The codec keeps each product's choice; whether they should agree is the owner's call. The six `Matrix` classes stay: they save macro names as newline-joined text, some carry a curve beside the routes, and they reload missing routes as the defaults rather than empty, so folding them in would change what sessions recall.
- Owner's call, 2026-12-08: both things left change what a session recalls: the six `Matrix` classes reload missing routes as the defaults, and a session without routes recalls none in Livecut but the defaults in the other three. Not planned without that decision.

**91. `Hotspot` is copied in four products.** (fixed)
- Where: `products/livecut-redux/ui/src/hotspot.h`, `products/pole-field/ui/src/hotspot.h`, `products/prism-vein/ui/src/hotspot.h`, `products/torus-glide/ui/src/hotspot.h` (all deleted)
- 94 lines each, differing only in namespace, licence line and (after this change) Livecut's header comment. Every product's `Context` derives from `hba::kit::Context`, and the class uses only `ctx_.scale`.
- Fix: one `hba::kit::Hotspot`, lifted from Livecut's GPL-3.0 copy.
- Fixed: `hba::kit::Hotspot` (`hotspot.h`), lifted from Livecut's copy; the four products' copies are gone.

**92. The FNV hash seed is copied 20 times with a digit missing.** (fixed)
- Where: [livecut theme.h:51](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/ui/src/theme.h#L51), [livecut kit_model.cpp:157](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/ui/src/kit_model.cpp#L157), [livecut OfflineRender.cpp:125](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/livecut-redux/src/OfflineRender.cpp#L125), and 17 more occurrences in datum, lineage, pole-field, prism-vein, strike-body, torus-glide, tract-form and valence; compare [cutline vary.cpp:62](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/cutline/core/src/vary.cpp#L62)
- `1469598103934665603ull` appears in 19 files across 9 products; FNV-1a's offset is `14695981039346656037`, which Cutline uses. The `Key` hasher in four `theme.h` files is the same copy. As a seed it still hashes, so nothing is broken, but correcting it changes every preset-fingerprint cache key.
- Fix: one shared hasher with the correct offset, accepting that cached fingerprints are rebuilt once.
- Fixed: `hba::core::Fnv1a` (`modules/core/include/hba/core/hash.h`) has the published offset and prime, and a test pins it to FNV-1a's test vectors. Every copy with the wrong offset uses it: the presets' print keys, the hit, anatomy and export keys, the editors' rest and redraw keys, the four `Key` classes in `theme.h`, Lineage's `Hash64`, the kit's `Hash` and shelf key, and Tract Form's test helper. Lineage's print key also multiplied by the wrong number (the mangled offset, not the prime). Every one of these keys an in-memory cache, so each is rebuilt once. Cutline's `vary.cpp` already had the right constants and is unchanged. So is Continuum's capture hash: it names capture files on disk, so changing it would duplicate each capture.

**93. Tract Form keeps a private, drifted copy of the shared modulation matrix.** (fixed)
- Where: [tf/modulation.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/tract-form/core/include/tf/modulation.h), [tf/params.h:225](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/tract-form/core/include/tf/params.h#L225); compare [hba/core/modulation.h:157](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/core/include/hba/core/modulation.h#L157)
- It copies about a dozen helpers (`applyModulation`, `ModRoute`, `modSums`, `modulated` and others) and redeclares `enum class ModScale`. The copies have drifted: the shared `applyModulation` returns early with `if (sum == 0.0)`, Tract Form's does not.
- Fix: alias to `hba::core` as Torus Glide does ([tg/modulation.h:86](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/torus-glide/core/include/tg/modulation.h#L86)). Accept up to one ulp of change on unmodulated octave-scale values.
- Fixed: `tf/modulation.h` (301 lines to 190) takes `ModScale`, `ModDestInfo`, `ModRoute`, the destination tables and the domain helpers from `hba::core`, as Torus Glide does; `routeSend`, `modSums` and `modulated` forward to the shared ones with Tract Form's sources. The engine smooths in `modDomain` and moves by `fromModDomain`, which were already the same, so what plays is unchanged. The shared `applyModulation` returns the clamped base when nothing moves a destination, where Tract Form's went through `exp2(log2(x))`: at most an ulp of a double away, which the cast to float every caller makes (the modulation rings, `tf-render`'s metrics) rounds back to the same value. A route to an out-of-range destination now sends nothing instead of moving the last one; routes load by parameter key (`modDestFor`), so none arrives.

**94. Continuum and Bench share DSP laws, an audition synth and lane ranges by copy.** (fixed; the rest is the owner's call)
- Where: [cn/dsp_law.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/continuum/core/include/cn/dsp_law.h), [bn/dsp_law.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/bench/core/include/bn/dsp_law.h), [continuum engine.cpp:88-264](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/continuum/engine/src/engine.cpp#L88-L264), [bench engine.cpp:380](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/bench/engine/src/engine.cpp#L380), [cn/params.h:325-327](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/continuum/core/include/cn/params.h#L325-L327), [bn/params.h:442-444](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/bench/core/include/bn/params.h#L442-L444)
- Both `dsp_law.h` files repeat `TiltCoefs`, `TiltState`, `tiltResponse`, `postFilterResponse`, `postChainMagDb`, the `svf*` helpers and `lr4*Mag`. `AuditionSynth` is copied in both engines. Both `params.h` hard-code the lane speed and swing ranges (`0.25f, 4.0f` / `0.50f, 0.75f`), where Lineage uses `hba::dsp::kLaneSpeedMin` and its siblings.
- Fix: move the tilt/SVF/LR4 magnitude laws and the audition synth into `modules/dsp` (or `plugin-host`), and use the `hba::dsp` lane constants. The values are identical, so recall is unchanged.
- Partly fixed: The SVF, LR4 and tilt prototypes (`bilinearRatio`, `svfLp`/`Hp`/`Bp`/`Notch`/`Allpass`, `lr4Lp`/`Hp`, `TiltCoefs`, `TiltState`, `tiltResponse`) are one copy in `hba/dsp/svf_response.h`, which Lineage's laws use too. Both `params.h` read the lane ranges from `hba::dsp`. The two `AuditionSynth`s are not copies: their pluck arps differ in cutoff, resonance and pan, so merging them would change one product's audition loop, which is the owner's call. The filter laws built on the prototypes (`postFilterResponse`, `postChainMagDb`) stay in each product, with its own `FilterMode`.
- Owner's call, 2026-12-08: one `AuditionSynth` for both changes one product's audition loop. Not planned without that decision. The filter laws stay with each product's `FilterMode`.

**95. Datum and Strike Body copy the host preset menu.** (fixed)
- Where: [datum PluginEditor.cpp:42](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/plugin/src/PluginEditor.cpp#L42), [strike-body PluginEditor.cpp:34](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/strike-body/plugin/src/PluginEditor.cpp#L34), [plugin_editor.h:182](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/plugin-host/include/hba/host/plugin_editor.h#L182)
- `openDatumPresetMenu` and `openStrikePresetMenu` repeat `StudioPluginEditor::openPresetMenu` line for line, then add "Start from" and "Mutate".
- Fix: give the base menu a hook to add items and handle their selection.
- Fixed: `StudioPluginEditor` asks the product for its preset-level items (`addPresetActions`) and hands their selection back (`presetAction`); Datum and Strike Body add their starting points and Mutate there instead of copying the menu.

**96. Datum keeps its starting-point labels twice, and both drums have their own render worker.** (fixed)
- Where: [datum PluginEditor.cpp:14](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/plugin/src/PluginEditor.cpp#L14), [datum PluginModel.cpp:223-310](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/plugin/src/PluginModel.cpp#L223-L310), [sb/archetypes.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/strike-body/core/include/sb/archetypes.h); [datum PluginModel.cpp:89](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/plugin/src/PluginModel.cpp#L89), [strike-body PluginModel.cpp:61](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/strike-body/plugin/src/PluginModel.cpp#L61)
- Datum names its starting points in `kStartingPoints` and again in `applyArchetype`'s switch; Strike Body keeps them once, in `core/archetypes.h`. Datum's `hitLoop` and Strike Body's `anatomyLoop` are the same render-the-latest-request worker, except that Strike Body's rests between renders.
- Fix: keep Datum's labels in one table, and share one worker.
- Partly fixed: The names are kept once, in `PluginModel::kStartingPoints`; the menu lists them and `applyArchetype` names the preset from them. A test checks the name a starting point gives.
- Fixed: The render worker is one `hba::host::LatestRender` (`latest_render.h`), with Strike Body's rest between renders as a setting. Tested in the shared modules.

**97. Pole Field and Torus Glide have largely parallel plugin layers.** (won't do)
- Where: [pole-field plugin/src](https://github.com/human-being-audio/human-being-audio/tree/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/pole-field/plugin/src), [torus-glide plugin/src](https://github.com/human-being-audio/human-being-audio/tree/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/torus-glide/plugin/src)
- `PluginModel.cpp` (about 290 of 365/390 lines differ) and `kit_model.cpp` (about 281 of 450/501) run in parallel, and `Telemetry.h`, `Parameters.cpp` and `Presets.cpp` are near-identical across products.
- Fix: extract the common parts as the next product needs them.
- Won't do as a change of its own, 2026-12-08: the fix is to extract a part when a product needs it, and that is how the shared parts left these layers since (`EditorBase`, `RouteStore`, `PresetLibrary`, `HostPrograms`, `PresetSaveFlow`).

**98. Every product forwards its editor to the host by hand.** (fixed)
- Where: each product's `ui/src/editor.cpp` (about 13 files)
- Each repeats the same four `DesignRect` constants and the host-forwarding methods (`attach`, `detach`, `setSize`, `eventFd`, `renderToPng`). `studio_editor.h`, which was meant for this, was deleted in this change because no product used it.
- Fix: adopt a kit-level forwarding base, or accept the copies.
- Fixed: `hba::kit::EditorBase` ([kit/editor.h](../modules/visage-ui/include/hba/kit/editor.h)) holds what a host and the tools drive: attach, detach, size, the root frame, the Linux event loop, a PNG at the editor's default size or any other, and the Shell for the script runner. Every product's `Editor` derives from it and binds the Shell its implementation owns, and keeps only its own methods (focus, Cutline's fill view, Ligature's chord selection and so on). Valence also drops the nine off-screen forwards the other twelve had already dropped; its snapshot tool drives the Shell as theirs do. The four `DesignRect` constants stay with each product, since they are its layout. The base header declares only `visage::Frame` and `Shell`, so a plug-in still includes `editor.h` without Visage's headers.

**99. The studio has two tanh soft clippers.** (checked)
- Where: [svf.h:119](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/dsp/include/hba/dsp/svf.h#L119), [limiter.h:20](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/dsp/include/hba/dsp/limiter.h#L20)
- `softS1Limit` (used by bench, torus-glide, pole-field, lineage, valence, and inside character.h, spice_drive.h, freq_shift.h and svf.h) and `softClip` match for finite input. They differ for NaN input (`softS1Limit` returns NaN, `softClip` 0) and for a ceiling at or below 1e-6 (`softS1Limit` passes x through).
- Fix: merge them if those two cases may change; it touches many audio paths.
- Checked 2026-12-08, kept: they are two laws, and do not match for finite input. `softS1Limit` is `ceiling * tanh(x / ceiling)`, which bends from zero (0.5 gives 0.462 at a ceiling of 1); `softClip` passes everything below its knee of 0.8 unchanged and bends only above it (0.5 gives 0.5). Making one of the other would change the level and harmonics of every stage that calls it.

**100. Datum and Ligature compute one-pole coefficients by hand.** (fixed)
- Where: [datum engine.cpp:703](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/engine/src/engine.cpp#L703), [:819](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/engine/src/engine.cpp#L819), [:1154](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/engine/src/engine.cpp#L1154), [sketch_synth.h:246](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/ligature/engine/src/sketch_synth.h#L246); shared [control.h:24](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/dsp/include/hba/dsp/control.h#L24)
- They write `1 - exp(-1/(tau*fs))` where `hba::dsp::onePoleCoef(tau, 1/fs)` exists. The grouping of the division differs, so the last bit can change and bit-exact reference tests could break.
- Fix: switch, and re-baseline any bit-exact tests.
- Fixed: The four sites call `hba::dsp::onePoleCoef`. No test held their last bit: Datum's bit-exact tests compare the engine with itself across block sizes and routes, and still pass.

**101. Products keep their own smoother, `hzToMidi` and `toDb`.** (fixed; the rest kept)
- Where: [valence engine.cpp:80](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/valence/engine/src/engine.cpp#L80), [torus-glide played.h:177](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/torus-glide/ui/src/played.h#L177), [prism-vein pictures.h:25](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/prism-vein/ui/src/pictures.h#L25), [torus-glide deck.cpp:51](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/torus-glide/ui/src/deck.cpp#L51), [datum deck.cpp:56](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/ui/src/deck.cpp#L56), [datum hit_view.cpp:41](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/datum/ui/src/hit_view.cpp#L41)
- Valence's `Smoother` starts from 0, whereas `hba::dsp::Smoother` jumps to the first value it sees. Torus Glide's `hzToMidi` floors at 1e-3, `pitch.h` at 1e-6. The four `toDb` helpers floor at 1e-9; the shared `gainToDb` floors at 1e-30 and `probe::toDb` at 1e-12. Each switch changes a start-up ramp or what a meter reads at silence.
- Fix: switch where the difference is acceptable, one product at a time.
- Partly fixed: Torus Glide's editor uses `pitch.h`'s `hzToMidi`. Everything it converts is at least 1 Hz, so neither floor applies and the values are the same. Checked, kept: Valence's `Smoother` doesn't start from 0. `prepare` sets it to the parameter's default and the first block snaps it to the live value, as the shared one does; it differs only in keeping its own coefficient, where `hba::dsp::Smoother` takes one each step. The four `toDb` helpers print their floor: a level at or below 1e-9 reads -180.0 dB, and would read -600.0 dB through `gainToDb`.

**102. Note naming is still implemented three times, and the kit's copy misnames very low notes.** (fixed)
- Fixed: `value_text` and the kit go through `note_name.h`, `hzToMidi` and `midiToHz`, and `kNoteNames` is gone. Names are unchanged for MIDI 0–127, except 286 float frequencies within 3e-6 of a semitone of a halfway point, where the old single-precision maths picked the wrong neighbour. Below MIDI 0 the kit now reads B-2 for MIDI -1. Tested.

**103. Two render tools have their own WAV reader.** (fixed)
- Where: [pv_render.cpp:36](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/prism-vein/tools/pv_render.cpp#L36), [continuum render.cpp:42](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/continuum/tools/render.cpp#L42)
- `hba_core` has only a writer (`wav.h`).
- Fix: add a shared `readWav` to `wav.h` and use it in both.
- Fixed: `hba::core::readWav` reads 16- and 24-bit PCM and 32-bit float, plain or `WAVE_FORMAT_EXTENSIBLE`, and returns nothing for anything else. `pv-render` and `cn-render` use it. Continuum's copy had rendered an extensible or unknown-format file as silence; it now fails with its message. Tested.

**104. Ligature's triple buffer resembles the shared sample exchange.** (checked)
- Where: [triple_buffer.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/products/ligature/engine/include/lg/triple_buffer.h), [sample_exchange.h](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/dsp/include/hba/dsp/sample_exchange.h)
- `lg::TripleBuffer` is close to `hba::dsp::SampleExchange`.
- Fix: check whether `SampleExchange` covers Ligature's use (see item 57) and switch if it does.
- Checked, kept: `SampleExchange` covers the use, but it keeps a fourth slot for `previous()`, which Ligature never reads, and a `CompiledSong` is 1.97 MB. Switching would cost about 2 MB per instance for nothing.

**105. Valence's route map is a more exact `MapTable`.** (fixed)
- Where: `products/valence/core/include/vl/route_map.h` (deleted), [curve.h:243](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/modules/dsp/include/hba/dsp/curve.h#L243)
- Valence's `RouteMap`, used by its engine, does what `hba::dsp::MapTable` does, more exactly.
- Fix: consider moving `RouteMap` into `modules/dsp` and measuring whether the other products should use it.
- Fixed: `hba::dsp::MapTable` is now `RouteMap`: the 256-step table, with every step near a breakpoint or straying more than 5e-4 from its chord evaluated exactly. Valence uses it, and `route_map.h` and its copy of the test are gone. Only Datum's and Strike Body's engines read maps through `MapTable` (directly and through `hba/core/modulation.h`'s `ModMapTables`); the other products evaluate the map exactly. Measured against `mapSource` on the editor's response shapes, the old table stayed within 3e-5 on straight segments, S-curve and Ease in, but missed by up to 0.088 of the swing on Ease out (0.175 bipolar, all in the first 1/256 of the travel), ramped across a cell at each of Steps' steps (a whole step wrong there; 1.1% of the travel off by more than 0.01), and missed a sharply bent knee by 0.36. The new one stays within 5e-4 everywhere and is exact on steps, so the two drums play steps and knees where the editor draws them. A read costs about 7 ns instead of 3.5 (Apple silicon, -O2); a build evaluates the map up to about a thousand times instead of 257, only when a route's map changes.

## Docs and skills

**106. Two skills' descriptions don't name Continuum or Bench.** (fixed)
- Fixed: Both descriptions name Continuum and Bench, and the macros skill covers effects.

**107. The porting guide's tier table has no Continuum or Bench.** (fixed)
- Where: [porting.md:9-13](https://github.com/human-being-audio/human-being-audio/blob/83ad03bff0dd5ce61bbb7eb8072e81d9774eea2a/.claude/skills/hba-plugin-editor/references/porting.md#L9-L13)
- The founder set the tiers on 2026-11-30, before both products existed.
- Fix: place Continuum and Bench in the table.
- Fixed: The six products begun after the tiers were set (Continuum, Bench, Conduit, Diptych, Aperture and Remanence) were built on the kit from their first commit, so they have nothing to port; a sentence under the table says so, and the table keeps the founder's three tiers. Lineage, which `studio.json` sells, keeps the Lab tier without "source only", and Prism Vein, also sold, is no longer "on hold". Moving any product between tiers stays the founder's call.

**108. The verify guide gives the instrument `auval` type for every product.** (fixed)
- Fixed: The guide gives `aumu`, `aumf` and `aumi`, and how to read the type from the built component as `release.yml` does.

**109. The showcase-clips guide cites Prism Vein names that no longer exist.** (fixed)
- Fixed: The history is kept and the current rule restated: Color about 0.5–0.7, chords from the preset's four slots or held MIDI.

**110. Tract Form's design spec describes the editor from before the kit.** (fixed)
- Fixed: the spec's Interface section now describes the kit editor: 1280×800 (minimum 960×600), the top bar, the stage and its eight stations, the deck's pages (Motion's six modulators, matrix and responses, and the library), the macro bar, and `setModCurve`. It says the revision notes' Interface sections are from before the kit.

## Found while fixing

**111. Valence's right-click menu on Filter 1's response opened at about half the click position in the off-screen editor.** (fixed)
- Where: Valence's UI harness: a right-click at (700, 585) opened the menu at (350, 295).
- Not checked in a host. It looks like a display-scale mismatch in the kit's menu placement or in the off-screen harness.
- Fix: check it in a host on a Retina display, then fix where the scale is lost.
- Fixed: It was the off-screen harness, not the editor. Without a native window, Visage's `setWindowDimensions` gives the editor the screen's scale but not the top-level frame above it, where `PopupMenu` attaches. On a Retina display a menu was therefore laid out at half scale: at half the click position and cut to the window's top-left quarter. A host's window sets both scales (`addToWindow`). `Shell::openOffscreen` now gives the top level the window's scale, and a screenshot of the same right-click shows the whole menu at the click.

**112. Continuum's automatic Sculpt step does not check for cancel.** (fixed)
- Fixed: `sculptStereoPhrase` takes the render's cancel check, asks it after the forward FFT and passes it to `renderSculptFromSource`, which asks every 8192 bins; `renderOffline` returns before its first block when it is cancelled during the bake. Tested.
