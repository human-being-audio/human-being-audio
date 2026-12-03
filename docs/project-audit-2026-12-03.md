# Project audit, 2026-12-03

This audit covered the whole repository: the 13 products, the shared modules, CI, the factory scripts, the website and the docs. The items below were left for the owner because they change behaviour, versions, shipped content or someone's workflow; the mechanical fixes went in with this change.

## Broken

**1. Strike Body strikes the preview hit twice on Mutate and on "Start from".**
- Where: [PluginEditor.cpp:68-72](../products/strike-body/plugin/src/PluginEditor.cpp#L68-L72), [PluginModel.cpp:172](../products/strike-body/plugin/src/PluginModel.cpp#L172)
- `mutateSound` and `loadArchetype` both go through `applyParamsBatch`, which already ends with `triggerAudition(Articulation::main, 1.0f)`. The preset-menu callback then calls `triggerAudition` again. The processor queues audition requests, so both play in the same audio block. Datum keeps one pending request and does not double.
- Fix: delete the two `model.triggerAudition` lines (69 and 72). If the menu's `kShownVelocity` is the intended level, use it at line 172.

**2. Cutline presets save and restore Hold and the other pad gestures.**
- Where: [Presets.cpp:58-60](../products/cutline/plugin/src/Presets.cpp#L58-L60), [Presets.cpp:83](../products/cutline/plugin/src/Presets.cpp#L83), [preset.cpp:128-136](../products/cutline/core/src/preset.cpp#L128-L136), [params.h:341-343](../products/cutline/core/include/cl/params.h#L341-L343)
- Load and save walk every parameter, and `serialisePreset` writes every value that differs from its default, so `padHold`, `padTouch`, `padX`, `padY` and `fillNow` are stored. A user preset saved with Hold engaged writes `"padHold": true` and engages Hold again on load; loading any preset releases a held pad. params.h says live gestures "are played, not edited" and "an Undo must never re-engage Hold". None of the 22 factory presets contain these keys.
- Fix: skip `isPerformanceParam(id)` in load, save and `serialisePreset`, as Livecut's `presetCarries` does ([preset.cpp:101](../products/livecut-redux/core/src/preset.cpp#L101)). Add a test.

**3. Strike Body and Cutline sessions keep the instance's values for parameters the session lacks.**
- Where: [strike-body PluginProcessor.cpp:193](../products/strike-body/plugin/src/PluginProcessor.cpp#L193), [cutline PluginProcessor.cpp:229](../products/cutline/plugin/src/PluginProcessor.cpp#L229)
- Both call `state.replaceState(juce::ValueTree::fromXml(*xml))` directly. In this JUCE version a parameter missing from the session keeps its current value, not its default. Pole Field ([PluginProcessor.cpp:237-246](../products/pole-field/plugin/src/PluginProcessor.cpp#L237-L246)), Livecut ([PluginProcessor.cpp:1124-1133](../products/livecut-redux/src/PluginProcessor.cpp#L1124-L1133)), Datum and Torus Glide add a default for every missing parameter first. Strike Body's recall fixture carries only 56 of its 73 parameters, and its sessions get no conversion (its presets get `parseLegacy`).
- Fix: copy Pole Field's loop over `kParams` before `replaceState` in both products. Decide whether older Strike Body sessions need converting.

**4. Ligature's A/B slots survive a session restore.**
- Where: [document.cpp:209-218](../products/ligature/core/src/document.cpp#L209-L218), [PluginProcessor.cpp:679](../products/ligature/plugin/src/PluginProcessor.cpp#L679), [PluginProcessor.cpp:685](../products/ligature/plugin/src/PluginProcessor.cpp#L685), [StudioHistory.h:141-148](../modules/studio-ui/StudioHistory.h#L141-L148)
- `setStateInformation` calls `document_.load(*song, false)`, which calls `history_.clearHistory()`. That drops the undo and redo stacks but, as its comment says, "A/B snapshots stay". After a host restore the A/B toggle brings back the replaced session's song. `Document::mirror` does the same. Tract Form ([PluginProcessor.cpp:267](../products/tract-form/plugin/src/PluginProcessor.cpp#L267)) and Valence ([PluginProcessor.cpp:375](../products/valence/plugin/src/PluginProcessor.cpp#L375)) reset the whole history.
- Fix: add a `Document::resetHistory()` that does `history_ = {};` and use it for non-undoable loads and in `mirror`.

**5. The website hides a product's Buy button whenever its GitHub release is missing.**
- Where: [page.jsx:77-87](../web/app/page.jsx#L77-L87)
- The per-product Buy link is rendered only inside `{release ? (…)}`. Valence, Continuum and Bench have no GitHub release yet, so none of them can be bought on its own, though all three are paid and in All Plugins 2027. When the GitHub fetch fails or hits its rate limit, every per-product Buy button disappears.
- Fix: render Buy outside the `release` check whenever `sold` is true.

**6. Bench clicks when a slot changes module.**
- Where: [modules.h:830](../products/bench/engine/src/modules.h#L830), [modules.h:868-874](../products/bench/engine/src/modules.h#L868-L874)
- The header promises a "click-free 8 ms fade on module change". The code resets the new module, sets `fade_ = 0.0` and drops the old module's output in the same sample, so only the new module fades in. A switch to Bypass returns before any fade. Both cases put a step in the signal.
- Fix: keep the outgoing module running for the fade and crossfade old into new, including into Bypass (dry). If a hard switch is intended, correct the comment.

**7. Continuum does not recall a sculpture captured from the input.** (owner's call)
- Where: [PluginProcessor.cpp:100-106](../products/continuum/plugin/src/PluginProcessor.cpp#L100-L106), [PluginProcessor.cpp:372](../products/continuum/plugin/src/PluginProcessor.cpp#L372), [SculptStore.cpp:94](../products/continuum/plugin/src/SculptStore.cpp#L94)
- The capture is never saved in state. A restore with no audio path sets `pendingClearUserAudio_`, which clears the user corpus and the sculpture. `SculptStore::requestResculpt` returns early when there is no cached source. So after a session is reopened, a preset that relies on a capture has no sculpture, and changing sculpt parameters cannot rebuild it.
- Fix: save the captured sculpture (or its source buffer) in state and rebuild it on restore. If that is not wanted, document that captures are not recalled and show "recapture" in the UI.

**8. A fresh Pole Field instance shows "Neuro Chew" but plays the defaults.**
- Where: [Presets.cpp:18](../products/pole-field/plugin/src/Presets.cpp#L18), [Presets.cpp:58](../products/pole-field/plugin/src/Presets.cpp#L58), [PluginProcessor.cpp:17-26](../products/pole-field/plugin/src/PluginProcessor.cpp#L17-L26), [modulation.cpp:50](../products/pole-field/core/src/modulation.cpp#L50)
- `kDefaultPreset = "Neuro Chew"` is only the fallback label. The engine starts with the generic macros (Vowel, Throat, Depth, Pitch, Reso, Drive, Motion, Spread) and the default routes. `neuro-chew.json` has the macros Comb, Razor, Hollow, Sink, Snarl, Smooth, Grit, Width and 20 routes. Datum, Strike Body and Torus Glide apply preset 0 in the constructor.
- Fix: load preset 0 in the constructor, or label a fresh instance "Init".

**9. Torus Glide shows two bypass switches in hosts.**
- Where: [params.h:530](../products/torus-glide/core/include/tg/params.h#L530); compare [strike-body PluginProcessor.h:44](../products/strike-body/plugin/src/PluginProcessor.h#L44)
- `bypass` is a host-automatable parameter, but Torus Glide has no `getBypassParameter()` override, so hosts add their own bypass beside it. Strike Body returns `state.getParameter("bypass")`.
- Fix: add the same override to Torus Glide's `PluginProcessor.h`.

**10. Three hand-made drag-outs skip the Linux X11 pointer release.**
- Where: [tract-form deck.cpp:932-939](../products/tract-form/ui/src/deck.cpp#L932-L939), [lineage stage.cpp:418-421](../products/lineage/ui/src/stage.cpp#L418-L421), [link_editor.cpp:97-106](../products/ligature/ui/src/link_editor.cpp#L97-L106), [link_editor.cpp:293-301](../products/ligature/ui/src/link_editor.cpp#L293-L301); compare [kit play.cpp:302](../modules/visage-ui/src/kit/play.cpp#L302)
- The kit's `DragOut` and Livecut call `hba::ui::releasePointerForFileDrag` because "Visage's X11 grab would keep the drag from starting", and the X11 test asserts the host gets `AlreadyGrabbed` until that release runs. Tract Form's `WavButton` (a private copy of `kit::DragOut`), Lineage's WAV drag and the Ligature Link editor's two drags (`SatBtn` and the roll's `onDragOut`) never call it. Not run on Linux.
- Fix: replace `WavButton` with `hba::kit::DragOut`. Add `#if defined(__linux__) hba::ui::releasePointerForFileDrag(*this, e);` to the Lineage and Link editor drag paths.

**11. Datum's starting points change parameters without host gestures.**
- Where: [PluginModel.cpp:311-317](../products/datum/plugin/src/PluginModel.cpp#L311-L317)
- `applyArchetype` calls `setValueNotifyingHost` for every parameter with no `beginChangeGesture`/`endChangeGesture`, so hosts can record it as unbracketed automation. Strike Body's `applyParamsBatch` and Datum's own `begin`/`end` path use gestures.
- Fix: wrap each changed parameter in a begin/end gesture, as `applyParamsBatch` does.

**12. A Quality change in Valence records an undo step that does nothing; in Datum it clears redo.**
- Where: [valence PluginModel.cpp:46-60](../products/valence/plugin/src/PluginModel.cpp#L46-L60), [valence PluginModel.cpp:101-106](../products/valence/plugin/src/PluginModel.cpp#L101-L106), [datum PluginModel.cpp:119-131](../products/datum/plugin/src/PluginModel.cpp#L119-L131); compare [tract-form PluginModel.cpp:33-43](../products/tract-form/plugin/src/PluginModel.cpp#L33-L43)
- Valence's `begin` and `beginNudge` record a step for every id, but `captureSnapshot` leaves out `quality`. The pushed step equals the current state, and `push` clears redo. Datum has the same gap; its `end` removes the empty step with `dropIfUnchanged`, but the redo stack is already gone. Valence also stamps coalescing with `juce::Time::getMillisecondCounter()`, a 32-bit counter that wraps, where Tract Form uses `currentTimeMillis`.
- Fix: copy Tract Form's `id != ParamId::quality` guard into Valence's `begin` and `beginNudge`, and add `quality` to Datum's exclusions in the same two functions.

**13. Cutline's preset fingerprint cache ignores the parameters it renders.**
- Where: [PluginModel.cpp:253](../products/cutline/plugin/src/PluginModel.cpp#L253), [PluginModel.cpp:263](../products/cutline/plugin/src/PluginModel.cpp#L263)
- The key hashes the name, category and groove bank, but the render job also reads Density, Dynamics … Velocity. A user preset overwritten with the same name and bank but a different Density shows the old fingerprint.
- Fix: put the parameters the job reads into the key, or hash `serialisePreset(preset)`.

**14. The kit reads `Context::dropTarget` as an index without a bounds check.**
- Where: [controls.cpp:477](../modules/visage-ui/src/kit/controls.cpp#L477), [controls.cpp:920](../modules/visage-ui/src/kit/controls.cpp#L920), [graph.cpp:295-296](../modules/visage-ui/src/kit/graph.cpp#L295-L296), [valence bench.cpp:190](../products/valence/ui/src/bench.cpp#L190)
- `Tape::~Tape` and `Graph::~Graph` erase from `modTargets`, but `dropTarget` is only recomputed on the next `carryMove`. If a target is destroyed during a carry, the index can point past the end. Only `carryDrop` checks the bounds ([mod.cpp:244](../modules/visage-ui/src/kit/mod.cpp#L244)).
- Fix: check `dropTarget < modTargets.size()` at each reader, or reset `dropTarget = -1` wherever targets are erased.

**15. `OfflineWavWorker` can force-kill its render thread.**
- Where: [offline_export.h:85](../modules/plugin-host/include/hba/host/offline_export.h#L85), [offline_export.h:93-98](../modules/plugin-host/include/hba/host/offline_export.h#L93-L98)
- A cancellable worker is stopped with `stopThread(kCancelledStopTimeoutMs)` (2000 ms). JUCE kills a thread that misses the timeout, and its docs warn the thread "could still be holding locks". A render that doesn't poll `RenderCancel` could wedge the host on unload.
- Fix: wait without a timeout (`stopThread()`), or log and leak the thread instead of killing it.

## Store and website

**16. `store.py` loses Polar's error text.**
- Where: [store.py:61-64](../factory/release/store.py#L61-L64), [store.py:74-76](../factory/release/store.py#L74-L76), [store.py:95-96](../factory/release/store.py#L95-L96)
- `urllib.request.urlopen` raises `HTTPError` for any status of 400 or more, so the `returned {status}: {data[:500]}` and part-failure messages only ever run against the test fake. A local server answering 422 gave `HTTP Error 422: Unprocessable Content` with no body. PR #165 says no workflow has run against Polar yet, so the first real failure will be hard to diagnose.
- Fix: in `_urlopen`, add `except urllib.error.HTTPError as e: return e.code, dict(e.headers), e.read()`. Consider an explicit `User-Agent`; nobody checked whether Polar rejects urllib's default.

**17. Opening an edition copies every product's read-me note into All Plugins.**
- Where: [store.py:172-184](../factory/release/store.py#L172-L184); [factory/release/README.md:40](../factory/release/README.md#L40), [README.md:103](../factory/release/README.md#L103)
- `open_edition` copies every non-archived file from each product's benefit. The README says each benefit was started with a note on the plug-in's licence and source, so All Plugins 2028 buyers would see 10 per-product notes. The docstring promises only "every installer".
- Fix: copy only files whose names match `release.assets` stems (for example `.pkg` or `-windows-x64.exe`), or archive the notes.

**18. A retry after a partial delivery lists installers twice.**
- Where: [store.py:150-157](../factory/release/store.py#L150-L157), [publish.yml:71-76](../.github/workflows/publish.yml#L71-L76)
- `deliver` uploads new Polar files on every run, and `publish.yml` skips only files already removed from the draft. If the product-benefit attach succeeds and an edition attach then fails, a rerun uploads the files again and the product's benefit lists two files with the same name. `bundle.yml`'s deliver job has the same gap.
- Fix: before uploading, look in the target benefits for a file with the same name and SHA-256 and reuse its id.

**19. A Preview deployment sends sandbox buyers back to the production site.**
- Where: [route.js:23](../web/app/api/checkout/route.js#L23)
- `createCheckout({ productId, item: key, origin: STUDIO.website })` always returns buyers to `https://humanbeingaudio.com/thanks`, which then counts `checkout_completed` for sandbox test purchases.
- Fix: use the request's origin (`new URL(request.url).origin`).

**20. Crawlers can create Polar checkouts.**
- Where: [page.jsx:84](../web/app/page.jsx#L84), [page.jsx:233](../web/app/page.jsx#L233), [route.js](../web/app/api/checkout/route.js)
- Buy links are plain GET links, and each request creates a Polar checkout and records `checkout_started`. The site has no `robots.txt` (no `app/robots.js`, nothing in `public/`) and no `rel="nofollow"`, so crawlers and link-preview bots will create checkouts and inflate the metric.
- Fix: add `rel="nofollow"` to Buy links and an `app/robots.js` that disallows `/api/`.

**21. The thanks page counts a completed checkout on every load.**
- Where: [thanks/page.jsx:30](../web/app/thanks/page.jsx#L30)
- `<TrackOnce name="checkout_completed" />` fires on every load of a static page, including refreshes and direct visits with no `checkout_id`.
- Fix: track only when the `checkout_id` query parameter is present.

**22. The website swallows store errors.**
- Where: [store.mjs:64](../web/lib/store.mjs#L64), [checkout.mjs:22](../web/lib/checkout.mjs#L22)
- When `POLAR_PRODUCT_IDS` is malformed JSON, `catch { return {}; }` turns the whole store off (Buy links and the bundle section disappear) with no log. `throw new Error("Polar checkout returned " + response.status)` drops Polar's error body, such as the 422 validation detail.
- Fix: `console.error` the parse failure, and put a truncated `await response.text()` into the error message.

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

**30. The single-product Windows installer lags the bundle installer.**
- Where: [windows.nsi:39-44](../factory/release/windows.nsi#L39-L44), [windows.nsi:69-81](../factory/release/windows.nsi#L69-L81); compare [windows-bundle.nsi:87](../factory/release/windows-bundle.nsi#L87), [windows-bundle.nsi:97](../factory/release/windows-bundle.nsi#L97)
- The product uninstaller never runs `RMDir "$PROGRAMFILES64\$%PUBLISHER%"`, so removing a single product leaves an empty `Human Being Audio` folder in Program Files. `.onInit`'s `MessageBox` has no `/SD IDOK`, so a silent install on 32-bit Windows would wait on a dialog.
- Fix: add both, as the bundle installer has them.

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

**38. Livecut's RTSan tag list has drifted: 61 of 530 test cases never run under RTSan.**
- Where: [livecut-redux CMakeLists.txt:258-260](../products/livecut-redux/CMakeLists.txt#L258-L260)
- Livecut lists the tags RTSan runs, while every other product uses `[engine]`. The missed cases include "Resonance routing and retuning allocate nothing in any source family" ([ResonanceIntegrationTests.cpp:152](../products/livecut-redux/tests/engine/ResonanceIntegrationTests.cpp#L152)), "The fixed plan queue handles dense subdivisions…" ([PerformTests.cpp:88](../products/livecut-redux/tests/engine/PerformTests.cpp#L88)), all 10 `[transform][span]` cases, 8 of 9 EffectsTests (`[comb]`, `[crusher]`) and 7 of 8 StraightTests.
- Fix: add `[resonance]`, `[perform]`, `[transform]`, `[straight]`, `[comb]` and `[crusher]`, or switch to an exclusion filter (for example `~[picture]~[studio]~[core]…`).

**39. The Actions cache is full again.**
- Where: [ci-audit-2026-11-30.md](ci-audit-2026-11-30.md) row 4 (already tracked)
- On 2026-12-03 the cache held 10.0 GB in 75 entries. 3.45 GB of it was superseded per-commit ccache on `main`; `ccache-mac-*` held 22 entries for 11 products (5.9 GB, about 270 MB each). One macOS refresh writes about 3.4 GB, so two between weekly sweeps push the cache past the limit and older entries are evicted.
- Fix: delete the superseded entry right after each `main` save (needs `actions: write`), or run the dead-cache sweep after each refresh push.

**40. `bundle.yml` also pins the Windows toolchain.** (owner's call)
- Where: [bundle.yml:131](../.github/workflows/bundle.yml#L131), [bundle.yml:136](../.github/workflows/bundle.yml#L136); the owner decision in [ci-audit-2026-11-30.md](ci-audit-2026-11-30.md) names only `native.yml`, `livecut.yml` and `release.yml`
- `key: llvm-win64-23.1.6` and `key: ccache-win64-4.14.3` appear here too. Bundle's payload jobs run the release tag's `cmake/windows-release.ps1`, so after a bump the cache key (read from `main`) and the installer pins (read from the tag) disagree. The cache hits, never re-saves, and every run reinstalls the 1.1 GB LLVM package.
- Fix: include `bundle.yml` in the bump. Optionally key on `hashFiles('cmake/windows-release.ps1')` so there are no literal versions to keep in step.

**41. The universal macOS release ccache key ignores the macOS Visage patch.**
- Where: [release.yml:121](../.github/workflows/release.yml#L121), [bundle.yml:157](../.github/workflows/bundle.yml#L157)
- The key hashes `StudioDependencies`, `native-presets`, `StudioHelpers` and `StudioProject`, but not `cmake/patches/macos/**` or `CPM.cmake`. There are no restore keys and a matching key never re-saves, so the files a Visage macOS patch touches recompile on every release build until one of the hashed files changes.
- Fix: add `cmake/patches/macos/**` to the hash.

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

**54. Tract Form's preset fingerprint trusts a route map's stored count.**
- Where: [PluginModel.cpp:170-171](../products/tract-form/plugin/src/PluginModel.cpp#L170-L171)
- `presetPrint` loops over `r.map.count` without clamping it, unlike the curves loop beside it.
- Fix: clamp the count to the map's capacity.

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

**58. 31 of Valence's 34 UI scripts cannot fail.**
- Where: [valence tests/ui/scripts](../products/valence/tests/ui/scripts), [t3.txt](../products/valence/tests/ui/scripts/t3.txt); also [tract-form library.txt](../products/tract-form/tests/ui/scripts/library.txt), [matrix.txt](../products/tract-form/tests/ui/scripts/matrix.txt), [pages.txt](../products/tract-form/tests/ui/scripts/pages.txt) and [ligature pages.txt](../products/ligature/tests/ui/scripts/pages.txt)
- They run in ctest through a glob but have no `expect`; only `graph.txt`, `motion.txt` and `responses.txt` assert anything. `t3.txt` is just `tick 3` and `shot t3-m1.png`; `chk`, `lf`, `hero`, `all`, `fin`, `p3`–`p7` and `t5` are screenshot sessions; `t8.txt` describes behaviours in comments but only prints `res1`; `m4.txt` and `p8.txt` time 700 frames with no threshold.
- Fix: turn the prints into `expect KEY VALUE [TOL]`, and move screenshot-only scripts out of the ctest glob.

**59. Valence keeps an old `userCurves` layer under the kit's shapes.**
- Where: [model.h:95-96](../products/valence/ui/include/vl/ui/model.h#L95-L96), [model.h:110-111](../products/valence/ui/include/vl/ui/model.h#L110-L111), [kit_model.cpp:455-456](../products/valence/ui/src/kit_model.cpp#L455-L456)
- The kit's `userShapes` overrides are marked `final` and forward to `userCurves`/`setUserCurves`.
- Fix: override `userShapes`/`setUserShapes` directly, as Tract Form does.

**60. Valence saves user presets through a file chooser and ignores write failures.**
- Where: [Presets.cpp:116-140](../products/valence/plugin/src/Presets.cpp#L116-L140)
- `saveUserPresetAsync` opens a `FileChooser` and ignores the `replaceWithText` result. Tract Form and Ligature use a name dialog.
- Fix: use the same name dialog and report a failed write.

**61. Valence's WAV import changes parameters without a gesture or undo step.**
- Where: [PluginProcessor.cpp:264](../products/valence/plugin/src/PluginProcessor.cpp#L264), [PluginProcessor.cpp:314-320](../products/valence/plugin/src/PluginProcessor.cpp#L314-L320), [PluginProcessor.h:53-61](../products/valence/plugin/src/PluginProcessor.h#L53-L61)
- `importUserWavFile` sets `osc1Wave` and `osc1Mode` with no gesture and records no undo step, and the user WAV is not part of `HistorySnapshot`.
- Fix: bracket the change in gestures and an undo step; decide whether the WAV belongs in the snapshot.

**62. Valence's brand folder is incomplete.** (owner's call)
- Where: [valence brand/](../products/valence/brand)
- It has only `icon-1024.png` and two SVGs: no `build.py`, tile, `.icns` or press kit. Tract Form and Ligature have full kits.
- Fix: build the rest of the kit.

### Pole Field

**63. Pole Field's input snapshot drains the meter's queue.**
- Where: [Analysis.cpp:16-24](../products/pole-field/plugin/src/Analysis.cpp#L16-L24)
- `snapshotInput` calls `in_.drainQueue`, so the input meter misses the peaks in what it drained.
- Fix: read the history without draining, or feed the drained peaks to the meter.

**64. Whether Pole Field allows modal loops depends on whether tests are built.**
- Where: [pole-field plugin/CMakeLists.txt:52](../products/pole-field/plugin/CMakeLists.txt#L52); also [cutline:56](../products/cutline/plugin/CMakeLists.txt#L56), [prism-vein:50](../products/prism-vein/plugin/CMakeLists.txt#L50), [ligature:50](../products/ligature/plugin/CMakeLists.txt#L50) and [ligature:100](../products/ligature/plugin/CMakeLists.txt#L100)
- `JUCE_MODAL_LOOPS_PERMITTED=$<BOOL:${PF_BUILD_TESTS}>` makes the shipped binary depend on a test option. No Pole Field test needs modal loops; Bench, Continuum, Datum, Lineage and Strike Body set it to 0.
- Fix: set it to 0 unless a product's tests need it, and then only for the test build.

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

**68. Every parameter change cancels the export render in Strike Body and Torus Glide.**
- Where: [strike-body PluginProcessor.cpp:65-66](../products/strike-body/plugin/src/PluginProcessor.cpp#L65-L66), [torus-glide PluginProcessor.cpp:68-69](../products/torus-glide/plugin/src/PluginProcessor.cpp#L68-L69); compare [datum PluginModel.h:121](../products/datum/plugin/src/PluginModel.h#L121), [datum PluginModel.cpp:196](../products/datum/plugin/src/PluginModel.cpp#L196)
- `parameterChanged` calls `bouncer.invalidate()` / `resampler.invalidate()` for every parameter, automation from the audio thread included. Datum waits for changes to settle (`kExportSettleMs = 150`), so moving automation does not cancel every render.
- Fix: use Datum's settle logic in both.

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

**75. A Cutline matrix route change outside a matrix edit records no undo step.**
- Where: [PluginModel.cpp:73-81](../products/cutline/plugin/src/PluginModel.cpp#L73-L81); compare [livecut PluginModel.cpp:132-140](../products/livecut-redux/src/PluginModel.cpp#L132-L140)
- Livecut's `setModRoute` makes the change its own undo step when no matrix edit or gesture is open; Cutline's doesn't.
- Fix: do as Livecut does.

**76. Cutline's snapshot tool exits 0 on a mistyped script path.**
- Where: [snapshot.cpp:20](../products/cutline/ui/tools/snapshot.cpp#L20), [snapshot.cpp:39](../products/cutline/ui/tools/snapshot.cpp#L39)
- `std::ifstream in(argv[2]);` is never checked, so a wrong path runs nothing. Livecut's harness returns 2. The usage string also leaves out `--chord`, which the top comment lists.
- Fix: check the stream and return 2; add `--chord` to the usage.

### Lineage

**77. `ln-plugin-snapshot` is built but used by nothing.**
- Where: [plugin/CMakeLists.txt:72-74](../products/lineage/plugin/CMakeLists.txt#L72-L74), [tools/snapshot.cpp](../products/lineage/plugin/tools/snapshot.cpp)
- No test, script, workflow or doc refers to it.
- Fix: delete the target and the source, or register it as a test or document its use.

### Continuum

**78. Continuum's preset constructor can reach `exporter` before it exists.**
- Where: [PluginProcessor.h:97-98](../products/continuum/plugin/src/PluginProcessor.h#L97-L98), [Presets.cpp:27-32](../products/continuum/plugin/src/Presets.cpp#L27-L32), [PluginProcessor.cpp:33-37](../products/continuum/plugin/src/PluginProcessor.cpp#L33-L37), [PluginProcessor.cpp:289](../products/continuum/plugin/src/PluginProcessor.cpp#L289)
- `presets` is declared, and so constructed, before `exporter`. The `Presets` constructor applies preset 0, whose auto-capture callback runs `triggerCaptureSculpt()`, which calls `exporter.invalidate()`. It is safe today only because preset 01 (Geodesic Choir) has no `autoCapture`; reordering the presets would make it undefined behaviour.
- Fix: declare `exporter` before `presets`, or apply the first preset in the processor constructor's body.

**79. Running Continuum's preset generator alone overwrites the audited macros.**
- Where: [continuum generate_presets.py](../products/continuum/tools/generate_presets.py); compare [bench generate_presets.py:425](../products/bench/tools/generate_presets.py#L425)
- Bench's generator runs `assign_macros.py` at the end; Continuum's does not. Generate followed by assign reproduces the committed bank; generate alone does not. `assign_macros.py --check` passes 36/36 for both today.
- Fix: run `assign_macros.py --rewrite` at the end of Continuum's generator, as Bench's does.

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

**85. The modulation sum adds an out-of-range destination to the last one.**
- Where: [modulation.h:218](../modules/core/include/hba/core/modulation.h#L218)
- `sum[std::min(static_cast<std::size_t>(route.dest), ND - 1)] += send;` quietly adds such a route to the last destination, while `routeSend` returns 0 for an out-of-range source. It matters only for corrupt or old preset routes.
- Fix: skip routes whose destination is out of range.

**86. The frequency shifter's comment probably states the wrong transition band.**
- Where: [freq_shift.h:4](../modules/dsp/include/hba/dsp/freq_shift.h#L4), [freq_shift.h:36](../modules/dsp/include/hba/dsp/freq_shift.h#L36)
- The comment says "~20 Hz transition", but the code uses `k = tan²((1 - 80/fs)·π/4)`, which is hiir's transition of 40/fs; the lower edge is nearer 40 Hz.
- Fix: check against hiir's design formula, then correct the comment.

**87. `writeMapJson` does not reject non-finite values.**
- Where: [preset_json.h:113-123](../modules/core/include/hba/core/preset_json.h#L113-L123); compare [preset_json.h:83-85](../modules/core/include/hba/core/preset_json.h#L83-L85)
- It clamps but has no `isfinite` check, unlike `writeCurveJson`. A NaN would be written as `null` and the whole map rejected when read back. Only corrupt data can reach it, because `addMapPoint` already cleans values.
- Fix: add the same `isfinite` guard.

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

**102. Note naming is still implemented three times, and the kit's copy misnames very low notes.**
- Where: [value_text.h:117-128](../modules/core/include/hba/core/value_text.h#L117-L128), [value_text.h:171](../modules/core/include/hba/core/value_text.h#L171), [kit text.cpp:78-84](../modules/visage-ui/src/kit/text.cpp#L78-L84); shared [note_name.h](../modules/core/include/hba/core/note_name.h), [pitch.h:12](../modules/dsp/include/hba/dsp/pitch.h#L12)
- `value_text_detail::kNoteNames` and `noteName(hz)` repeat `midiNoteName`/`hzToNoteName`, and `noteHz` ends with the `midiToHz` expression. The kit's `noteName(float hz)` uses `midi / 12 - 1`, which truncates toward zero, so MIDI -1 prints "B-1" instead of "B-2". This is UI text only.
- Fix: route all of them through `note_name.h` and `midiToHz`.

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

**106. Two skills' descriptions don't name Continuum or Bench.**
- Where: [hba-plugin-editor SKILL.md:3](../.claude/skills/hba-plugin-editor/SKILL.md#L3), [hba-preset-macros SKILL.md:3](../.claude/skills/hba-preset-macros/SKILL.md#L3)
- hba-plugin-editor lists eleven products. hba-preset-macros says "any HBA instrument", and both new products are effects, so neither skill triggers reliably for them.
- Fix: add Continuum and Bench (and "effect" for the macros skill).

**107. The porting guide's tier table has no Continuum or Bench.** (owner's call)
- Where: [porting.md:9-13](../.claude/skills/hba-plugin-editor/references/porting.md#L9-L13)
- The founder set the tiers on 2026-11-30, before both products existed.
- Fix: place Continuum and Bench in the table.

**108. The verify guide gives the instrument `auval` type for every product.**
- Where: [verify.md:20](../.claude/skills/hba-plugin-editor/references/verify.md#L20)
- `auval -v aumu …` is correct only for instruments. Effects need `aumf`, and the MIDI effects (Cutline, Ligature) need `aumi`.
- Fix: give all three types, or read the type from the component's `Info.plist` as `release.yml` does.

**109. The showcase-clips guide cites Prism Vein names that no longer exist.**
- Where: [showcase-clips.md:19-25](../.claude/skills/hba-product-media/references/showcase-clips.md#L19-L25)
- It uses `demoAudition`, "Source (`inHarmMix`) ~0.7" and "the preset's `chordMask`". None of the three exist in `products/prism-vein`, and `products.md:180` says "Removed since v1: Source (`inHarmMix`)".
- Fix: keep the history, but restate the current rule: Color about 0.5–0.7, and the chords come from the preset's four slots or held MIDI.

**110. Tract Form's design spec describes the editor from before the kit.**
- Where: [2026-11-15-tract-form-design.md:359-399](../products/tract-form/docs/superpowers/specs/2026-11-15-tract-form-design.md#L359-L399); compare [editor.h:20-24](../products/tract-form/ui/include/tf/ui/editor.h#L20-L24)
- It says "Default 1280×762 logical pixels, minimum 960×572"; the code is 1280×800 and 960×600. It also describes one screen with no tabs, a seven-column graph, an "Interim" Movement panel, a Voice bar, macros in the top bar, and a `setCustomModCurve` that no longer exists.
- Fix: rewrite the Interface section to match the kit editor.
