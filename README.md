# Human Being Audio

Open-source plugins, made with AI assistance by professional engineers with audio experience, and with love, care and support. All of the source is here under the GPL or AGPL. Livecut Redux, Pole Field and Datum are free to download; the signed macOS, Windows and Linux installers of the others, with updates and support, are sold at [humanbeingaudio.com](https://humanbeingaudio.com). The names are covered by the [trademark policy](TRADEMARKS.md).

The studio makes twenty-three plugins. [Datum](products/datum) designs kicks, [Strike Body](products/strike-body) synthesizes percussion, and [Cutline](products/cutline) sequences drums and slices MIDI. [Livecut Redux](products/livecut-redux) slices live audio, [Pole Field](products/pole-field) morphs Z-plane filterbanks, [Diptych](products/diptych) wires any two of the studio's filters together under a modulation matrix, [Prism Vein](products/prism-vein) resonates audio into chordal color bass, [Aperture](products/aperture) pairs a Dark Velvet Noise chamber with an eight-line Kronecker FDN reverb, [Remanence](products/remanence) models Jiles–Atherton tape hysteresis over a four-head dub delay, [Crestline](products/crestline) shapes loudness with dispersion, 3-band OTT, Bark masking clipping and a 4× limiter, and [Coriolis](products/coriolis) cross-couples four modulation and nonlinear-resonance nodes in an Orbital Morph Arena. [Continuum](products/continuum) glides the partials inside a sound into the harmony you choose, with echoes that resolve into it, [Bench](products/bench) splits a signal into phase-coherent lanes for multiband modular effects, [Conduit](products/conduit) parts colliding mixes with 24-band acoustic force fields, 0° sub phase lock and a lock-free cross-track Peer Bus, and [Recoil](products/recoil) bridges rhythm and pitch through a ballistic continuum instrument and break-to-tone FX. [Tract Form](products/tract-form), [Lineage](products/lineage), [Torus Glide](products/torus-glide), [Valence](products/valence), [Tessera](products/tessera), [Halide](products/halide), [Vernier](products/vernier) and [Catenary](products/catenary) cover sub-locked neuro bass, layered Reese synthesis, pitch-manifold glides, dual-filter polyphonic wavetable synthesis, 2D Voronoi granular timbre terrain, thru-zero linear FM with dual nonlinear filters, loop-window sampling through a clocked vintage converter and a morphing z-plane filter, and dispersive waveguide physical modeling with VPM and formant cavities. Each product owns its sound, presets, stable plugin IDs, license and release version. The [studio website](https://humanbeingaudio.com) lives in the same checkout.

## First build

Clone the repository and choose a directory under `products/`. All dependencies are fetched and cached automatically via `cmake/CPM.cmake` (no git submodules required).

```sh
git clone https://github.com/human-being-audio/human-being-audio.git
cd human-being-audio/products/livecut-redux
cmake --workflow --preset check
```

The workflow configures, builds and tests the selected product. The first configure fetches its pinned dependencies (`JUCE 9.0.6`, `Visage v1.0.0`, `nlohmann_json 3.12.0`, `Catch2 3.16.1`). To reuse those sources between builds and products, set `CPM_SOURCE_CACHE` to a writable directory. Set `CMAKE_BUILD_PARALLEL_LEVEL` to suit the memory available on your machine. Livecut’s tests also support `ctest --preset dev --parallel 4`. For daily edits, `cmake --build --preset dev` reuses the existing build.

| Native environment | One-time setup |
| --- | --- |
| macOS | Install Xcode with its command-line tools, CMake 3.25+ and Ninja. Use Apple Clang. The development preset builds for the current CPU and the release preset builds arm64 and x86_64. |
| Windows x64 | Open the x64 Visual Studio developer shell with the Desktop development with C++ workload, Windows SDK, CMake and Ninja on PATH. Put upstream LLVM on PATH and set PowerShell variables `$env:CC = 'clang'` and `$env:CXX = 'clang++'` before the first configure (see `cmake/windows-release.ps1`). CI uses the upstream LLVM release that script pins, with Visual Studio 2026 on GitHub's `windows-2025-vs2026` image. Use a fresh build directory when changing compiler. |
| Ubuntu 26.04 x86_64 | At the repo root run `sudo apt-get update` and `xargs -a cmake/ubuntu-26.04-packages.txt sudo apt-get install --no-install-recommends`. Set `export CC=clang-22 CXX=clang++-22`. On a headless machine prefix the workflow or CTest command with `xvfb-run -a ../../cmake/with-window-manager.sh` from the product directory. Livecut’s editor tests exercise real window and focus behavior. |

Studio engines check at configure time that the compiler both accepts an annotated audio function and rejects an allocation inside it. See [Clang function effect analysis](https://clang.llvm.org/docs/FunctionEffectAnalysis.html).

## Builds and tests

```sh
# Run inside the selected product
cmake --preset release
cmake --build --preset release
ctest --preset release

# Shorter loop for engine work (no JUCE/Visage)
cmake --preset engine
cmake --build --preset engine
ctest --preset engine
```

Release targets produce VST3 and CLAP bundles and a standalone application on all three platforms and an Audio Unit on macOS (website and store claims follow `studio.json`'s `formatsNotOffered` until releases ship a format). Find Livecut outputs in `build/release/Livecut_artefacts/Release/` and other products' outputs under `build/release/plugin/*_artefacts/Release/`. These are developer builds. To produce signed installers and a public release, follow the [studio release guide](factory/release/README.md). The build presets leave installed plugins alone.

When switching JUCE versions, `cmake/JuceHelperBuilds.cmake` automatically drops stale `juceaide` and VST3 manifest helper sub-builds made from another JUCE source path so existing build directories keep configuring, while reusing the shared CPM source cache.

CTest covers the product engines and host integrations. Tract Form also runs its Apple libmalloc instrumentation on macOS. See each product's tests for host state, presets and DSP behavior.

## C++ editor and quality checks

Use LLVM 22 for clang-format, clang-tidy and clangd, and keep building with the native compiler from the table above.
Ubuntu 26.04 provides `clang-format-22 clang-tidy-22 clangd-22 libclang-rt-22-dev`. On macOS run
`brew install llvm@22` and point your editor at the tools in `$(brew --prefix llvm@22)/bin`.
Enable clangd and format on save. The repository's `.clang-format`, `.clang-tidy` and `.clangd` set the same
rules for every product. clangd skips inline header bodies and misreports some standard-library calls as blocking,
so `.clangd` turns the function-effect diagnostics off in the editor. The engine compiler still enforces them.

- **Editor** — configure and build each product you work on with the existing `dev` preset.
  From the repository root run `python3 factory/quality/native.py editor` to index every registered
  product, or append the product slugs you want. Repeat after changing CMake sources or flags.
  The root database contains one command per studio source, including consumers of the shared headers.
  Vendor and generated source files are excluded from background indexing.
- **Format** — use LLVM 22 in your editor or run `git clang-format origin/main` with its tools on PATH. CI checks changed lines.
- **Lint** — inside a configured and built product run `cmake --build --preset lint`. This uses
  the actual generated headers and compiler options. Put the LLVM 22 tools on PATH for this command. CI checks modified translation units.
  A header or build configuration change checks every studio translation unit for its consumers.
- **Real-time audio** — on Ubuntu run `cmake --workflow --preset rtsan`
  inside a product. This instruments the engine and exercises its real render paths under LLVM's
  RealtimeSanitizer. For ordinary product changes, CI runs this check in the merge queue. Pull requests that
  change platform CI inputs also run it before queuing. Signed release presets are independent.
- **New products** — register the slug in `studio.json` and include `cmake/native-test-presets.json`
  from the product presets; its tests then run four at a time, so a test that holds the engine to a wall-clock
  budget is discovered `RUN_SERIAL`, as Datum's is. Mark the real DSP render entry point `[[clang::nonblocking]]`.
  In the test CMakeLists, when `HBA_RTSAN` is on, call `hba_realtime_suite(target)` in place of ordinary Catch2
  discovery for the engine tests, or `hba_realtime_suite(target "~[timing]")` to leave out the tests that read a
  clock. CI discovers products from the catalogue. The real-time preset fails when it discovers no tests.

## Working across the studio

| When you are working on… | Start here | What belongs there |
| --- | --- | --- |
| A product name, publisher, website or plug-in identity | [Studio catalogue](studio.json) and [CMake integration](cmake/StudioProduct.cmake) | The catalogue feeds every product. Bundle and host IDs are permanent once shipped. |
| Shared About screens and installation artwork | [the About page](modules/plugin-host/include/hba/host/plugin_editor.h) and [design handoff](design/README.md) | Change the masthead, source link and keyboard behavior once. Each product owns the controls that make it an instrument or effect. |
| A sound or algorithm | [Research](research/README.md), [gain study](research/gain/README.md) and [shared DSP](modules/dsp) | Compare a reference render with the candidate before moving an operation into the shared engines. |
| A release | [Factory guide](factory/release/README.md) and [Studio release workflow](.github/workflows/release.yml) | Each product has its own version and musician-facing notes. One dispatch builds, signs, validates and publishes the three packages. |
| The catalogue | [Website source](web) and [live downloads](https://humanbeingaudio.com/#plugins) | Product descriptions and demos live with the site. Published platform links and checksums come from the release records. |

For the next product, reserve its slug and stable identifiers in the catalogue, then implement its processor and editor under `products/<slug>`. Follow an existing product's CMake integration for the shared UI and native presets. Put its own DSP regression tests and a host-state fixture beside the integration, register it in the release selector, and add catalogue copy and media when it is ready to show. The first release should exercise the same installed-package checks as the existing products.

The protected `main` branch requires an up-to-date pull request and the GitHub Actions check
`Studio PR checks`. That check waits for every job selected for the change. A documentation-only
PR runs the workflow planner and the required check. Pull requests and the merge queue restore compiler caches from
`main` without saving their own. A pull request is a Linux check: the planner's repo rules, format, the modules suite,
the website and factory jobs when selected, and the Ubuntu build and tests of every selected plug-in, with no macOS,
Windows, Livecut or RealtimeSanitizer job. Build and test on your own machine before pushing. A pull request that
changes what those jobs read (`PLATFORM_CI_INPUTS` in `factory/quality/native.py`: `native.yml`, `macos-product.yml`,
`livecut.yml`, the macOS and Windows toolchains and patches, `pluginval.sh`, `clap-validator.sh`, plugin-host's macOS- and Windows-only
tests) runs them too, as the merge queue does, except on macOS: no pull request builds there. The merge queue builds
and tests every selected plug-in on Linux, RealtimeSanitizer included; on Windows and macOS it builds and tests the
plug-ins whose own files the change touches, however many, plus, when a shared change selects more, the sample of
three `BEFORE_MERGE_SAMPLE`: Cutline, Valence and Pole Field. Nothing merges unbuilt on a platform, so a merge
waits for macOS runners. Every platform's job is a batch: one runner builds, tests and validates its plug-ins in
turn, one step each (`BATCH` in `native.py`: eight on Ubuntu and macOS, twelve on Windows, every plug-in under
RealtimeSanitizer), so a merge of every plug-in plans about a dozen jobs and a pull request a handful.
Windows there also builds Torus Glide's shared editor target,
which holds plugin-host's Windows editor tests, when the sample leaves Torus Glide out, and every plug-in when the change
touches the Windows toolchain (`cmake/windows-release.ps1`, `cmake/patches/windows/`). `main` runs on a two-hour schedule
(or manual dispatch, never per merge) and builds everything merged
since its last green build, one build at a time: every selected plug-in on every platform with its tests, Livecut
Redux's included, and every job whose cache the change made stale (dependencies, toolchains, compiler flags, the website lockfile or a workflow's cache keys)
and saves fresh caches. A failure that only a plug-in outside the sample shows therefore reaches `main` and fails
its build, which then covers the same range again until it is green. See the [measured PR timings](docs/native-pr-timing.md).

## Website development

The [live website](https://humanbeingaudio.com) is a Next.js App Router application in [web/](web). From that directory run `npm ci` and `npm run dev`. For a production check, run `npm test`, `npm run build`, `npx playwright install chromium` and `npm run test:e2e`. Vercel builds the site from the studio repository. The server reads public release manifests, verifies asset sizes and SHA-256 digests against GitHub, and revalidates the catalogue every minute. The download and source links work without JavaScript. Buy links go to `/api/checkout`, which opens a Polar checkout for one paid plugin or the All Plugins edition on sale (`store.bundle.edition` in `studio.json`). Set `STUDIO_RELEASES_TOKEN` (a read-only GitHub token; without it the release reads are unauthenticated and share GitHub's 60-requests-an-hour limit) and `POLAR_ACCESS_TOKEN` (an organization token with `checkouts:write`), `POLAR_SERVER` (`production`, or anything else for the sandbox) and `POLAR_PRODUCT_IDS` (JSON mapping each paid slug and each `edition-<year>`, such as `edition-2027`, to its Polar product id) per Vercel environment. A deployment offers for sale only what it has a token and a product id for: elsewhere it shows no Buy link, hides the All Plugins section, and keeps linking a paid plugin's installers while they are still on its GitHub release. A Buy link that reaches a deployment without them, or a checkout Polar refuses, answers that the store is unavailable. Vercel Web Analytics counts page views, download and Buy clicks, checkouts started and checkouts completed; enable it on the Vercel project. A visit's `utm_*` tags ride from the page it lands on to `/api/checkout`, which saves them in the Polar order's metadata (the scheme is `web/lib/utm.ts`). In `web/`, `node scripts/tracked-links.ts` prints the tracked links for each channel, and `node --env-file=.env.production.local scripts/orders-by-source.ts` prints orders and revenue by source (a token with `orders:read`). `node scripts/youtube-copy.ts --thumbnails <dir>` prints the YouTube channel's copy and each Product Sessions film's title, description and chapters, with tracked links, and writes the films' posters as JPEG thumbnails.

All studio products include [the studio CMake presets](cmake/native-presets.json) and retain independent configure roots. Their About screens use [the plug-in host module](modules/plugin-host) and their interfaces share [the Visage UI module](modules/visage-ui). [The studio catalogue](studio.json) supplies product identity to JUCE and packaging. The DSP engines keep their independent signal paths and tests. The site and the native build do not depend on each other's toolchains.

## Source history and licenses

Livecut Redux and Tract Form were originally imported from standalone repositories whose main commits are ancestors of this monorepo; newer products were authored directly here. To follow an imported file across the boundary, use its original path at the pinned commit. The 45 original public branch and tag tips are preserved as archival tags under `archive/<product>/heads/` and `archive/<product>/tags/`. The original repositories are read-only archives. Use the [studio releases](https://github.com/human-being-audio/human-being-audio/releases) for current downloads and the [studio issue tracker](https://github.com/human-being-audio/human-being-audio/issues) for all plugins.

| Product | Imported source | License |
| --- | --- | --- |
| Livecut Redux | [307e169](https://github.com/seandearnaley/livecut/commit/307e169e360019d9e1d48858fa46cfcfbda548ea) | [Livecut license](products/livecut-redux/LICENSE) and [credits](products/livecut-redux/README.md#credits) |
| Tract Form | [c79ada9](https://github.com/seandearnaley/tract-form/commit/c79ada94f102598c0e193e2111a7e82ee5eac73d) | [Tract Form license](products/tract-form/LICENSE) |
