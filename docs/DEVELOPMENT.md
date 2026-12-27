# Development

How to set up a machine, build and test a plugin, and land a change. For what the studio makes, see the [README](../README.md).

## First build

Clone the repository and choose a directory under `products/`. All dependencies are fetched and cached automatically via `cmake/CPM.cmake` (no git submodules required).

```sh
git clone https://github.com/human-being-audio/human-being-audio.git
cd human-being-audio/products/livecut-redux
cmake --workflow --preset check
```

The workflow configures, builds and tests the selected product. The first configure fetches its pinned dependencies (`JUCE 9.0.7`, `Visage v1.0.0`, `nlohmann_json 3.12.0`, `Catch2 3.16.1`). To reuse those sources between builds and products, set `CPM_SOURCE_CACHE` to a writable directory. Set `CMAKE_BUILD_PARALLEL_LEVEL` to suit the memory available on your machine. Livecut’s tests also support `ctest --preset dev --parallel 4`. For daily edits, `cmake --build --preset dev` reuses the existing build.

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

Release targets produce VST3 and CLAP bundles and a standalone application on all three platforms and an Audio Unit on macOS (website and store claims follow `studio.json`'s `formatsNotOffered` until releases ship a format). Find Livecut outputs in `build/release/Livecut_artefacts/Release/` and other products' outputs under `build/release/plugin/*_artefacts/Release/`. These are developer builds. To produce signed installers and a public release, follow the [studio release guide](../factory/release/README.md). The build presets leave installed plugins alone.

When switching JUCE versions, `cmake/JuceHelperBuilds.cmake` automatically drops stale `juceaide` and VST3 manifest helper sub-builds made from another JUCE source path so existing build directories keep configuring, while reusing the shared CPM source cache.

CTest covers the product engines and host integrations. See each product's tests for host state, presets and DSP behavior.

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
- **Format** — use LLVM 22 in your editor, or run `python3 factory/quality/ready.py`, which formats what changed since
  `main` and runs CI's quick checks. CI checks changed lines.
- **Lint** — inside a configured and built product run `cmake --build --preset lint`. This uses
  the actual generated headers and compiler options. Put the LLVM 22 tools on PATH for this command. CI checks modified translation units.
  A header change also checks each unit whose last compile read that header. A build configuration change checks every
  unit of the products it reaches.
- **Real-time audio** — on Ubuntu run `cmake --workflow --preset rtsan`
  inside a product. This instruments the engine and exercises its real render paths under LLVM's
  RealtimeSanitizer. For ordinary product changes, CI runs this check in the merge queue. Pull requests that
  change platform CI inputs also run it before queuing. Signed release presets are independent.
- **New products** — register the slug in `studio.json` and include `cmake/native-test-presets.json`
  from the product presets; its tests then run four at a time, so a test that holds the engine to a wall-clock
  budget is discovered `RUN_SERIAL`, as Kick Stencil's is. Mark the real DSP render entry point `[[clang::nonblocking]]`.
  In the test CMakeLists, when `HBA_RTSAN` is on, call `hba_realtime_suite(target)` in place of ordinary Catch2
  discovery for the engine tests, or `hba_realtime_suite(target "~[timing]")` to leave out the tests that read a
  clock. CI discovers products from the catalogue. The real-time preset fails when it discovers no tests.

## Working across the studio

The studio principles cover [which ideas deserve a product](PRODUCT.md), [how it should sound and feel](DESIGN.md), [how we protect the player’s work](SECURITY.md) and [what the software must prove](ENGINEERING.md). Use the [one-page brief](HBA-Product-Brief.md) for a new product or major feature.

| When you are working on… | Start here | What belongs there |
| --- | --- | --- |
| A product name, publisher, website or plug-in identity | [Studio catalogue](../studio.json) and [CMake integration](../cmake/StudioProduct.cmake) | The catalogue feeds every product. Bundle and host IDs are permanent once shipped. |
| Shared About screens and installation artwork | [the About page](../modules/plugin-host/include/hba/host/about_page.h) and [design handoff](../design/README.md) | Change the masthead, source link and keyboard behavior once. Each product owns the controls that make it an instrument or effect. |
| A sound or algorithm | [Research](../research/README.md), [gain study](../research/gain/README.md) and [shared DSP](../modules/dsp) | Compare a reference render with the candidate before moving an operation into the shared engines. |
| A release | [Factory guide](../factory/release/README.md) and [Studio release workflow](../.github/workflows/release.yml) | Each product has its own version and musician-facing notes. One dispatch builds, signs, validates and publishes the three packages. |
| The catalogue | [Website source](../web) and [live downloads](https://humanbeingaudio.com/#plugins) | Product descriptions and demos live with the site. Published platform links and checksums come from the release records. |

For the next product, reserve its slug and stable identifiers in the catalogue, then implement its processor and editor under `products/<slug>`. Follow an existing product's CMake integration for the shared UI and native presets. Put its own DSP regression tests and a host-state fixture beside the integration, register it in the release selector, and add catalogue copy and media when it is ready to show. The first release should exercise the same installed-package checks as the existing products.

The protected `main` branch requires the merge queue and `Studio PR checks`. That check requires every selected
job to succeed. A documentation-only change runs the planner and the required check. Build and test locally before
pushing. Ordinary pull requests run the selected Linux checks, including the Ubuntu build and tests of every
affected product. When C++ changes, they also build on Windows, without running tests or validators there: the
changed products, a sample of the others that shared code reaches, Livecut Redux and the modules suite when affected.
Pull requests that change platform tooling (`PLATFORM_CI_INPUTS` in `factory/quality/native.py`)
also exercise relevant platform jobs. They leave macOS runners to the queue and main. On Windows a tooling PR
builds the changed products, a sample of other consumers and Torus Glide's shared editor tests. A Windows
toolchain change builds every product there.

The merge queue and main use the same plan for the same changes. The queue runs the full selected product suites
on Windows, macOS and Linux, including Livecut Redux, clang-tidy and the Linux RealtimeSanitizer suite. It leaves out
a Linux job that the pull request's own run passed less than three hours earlier on the same tree and base, and its
plan job's summary links that run. The factory job always runs again.
A shared header can select every product. Each platform builds products in batches, one step per product on
the same runner. The queue checks each candidate against its merge group base, then moves main to that commit.
Main's build covers everything since its last green build and saves the caches that pull requests and merge groups
restore. Where the queue passed every commit in that range, main's build compiles for those caches and leaves out the
product tests, clang-tidy and the validators. It runs them all when any commit has no green queue run, when main's last
build was red, or when started by hand with `gh workflow run native.yml -f full=true`. Queue watch starts main's build
when due. A red range stays in scope until it passes.
See the [measured PR timings](native-pr-timing.md).

## Website development

The [live website](https://humanbeingaudio.com) is a Next.js App Router application in [web/](../web). From that directory run `npm ci` and `npm run dev`. For a production check, run `npm test`, `npm run build`, `npx playwright install chromium` and `npm run test:e2e`. Vercel builds the site from the studio repository. The server reads public release manifests, verifies asset sizes and SHA-256 digests against GitHub, and revalidates the catalogue every minute. The download and source links work without JavaScript. Buy links go to `/api/checkout`, which opens a Polar checkout for one paid plugin or the All Plugins edition on sale (`store.bundle.edition` in `studio.json`). Set `STUDIO_RELEASES_TOKEN` (a read-only GitHub token; without it the release reads are unauthenticated and share GitHub's 60-requests-an-hour limit) and `POLAR_ACCESS_TOKEN` (an organization token with `checkouts:write`), `POLAR_SERVER` (`production`, or anything else for the sandbox) and `POLAR_PRODUCT_IDS` (JSON mapping each paid slug and each `edition-<year>`, such as `edition-2027`, to its Polar product id) per Vercel environment. A deployment offers for sale only what it has a token and a product id for: elsewhere it shows no Buy link, hides the All Plugins section, and keeps linking a paid plugin's installers while they are still on its GitHub release. A Buy link that reaches a deployment without them, or a checkout Polar refuses, answers that the store is unavailable. Vercel Web Analytics counts page views, download and Buy clicks, checkouts started and checkouts completed; enable it on the Vercel project. A visit's `utm_*` tags ride from the page it lands on to `/api/checkout`, which saves them in the Polar order's metadata (the scheme is `web/lib/utm.ts`). In `web/`, `node scripts/tracked-links.ts` prints the tracked links for each channel, and `node --env-file=.env.production.local scripts/orders-by-source.ts` prints orders and revenue by source (a token with `orders:read`). `node scripts/youtube-copy.ts --thumbnails <dir>` prints the YouTube channel's copy and each Product Sessions film's title, description and chapters, with tracked links, and writes the films' posters as JPEG thumbnails.

All studio products include [the studio CMake presets](../cmake/native-presets.json) and retain independent configure roots. Their About screens use [the plug-in host module](../modules/plugin-host) and their interfaces share [the Visage UI module](../modules/visage-ui). [The studio catalogue](../studio.json) supplies product identity to JUCE and packaging. The DSP engines keep their independent signal paths and tests. The site and the native build do not depend on each other's toolchains.

## Source history

Livecut Redux and Tract Form were originally imported from standalone repositories whose main commits are ancestors of this monorepo; newer products were authored directly here. To follow an imported file across the boundary, use its original path at the pinned commit. The 45 original public branch and tag tips are preserved as archival tags under `archive/<product>/heads/` and `archive/<product>/tags/`. The original repositories are read-only archives. Use the [studio releases](https://github.com/human-being-audio/human-being-audio/releases) for current downloads and the [studio issue tracker](https://github.com/human-being-audio/human-being-audio/issues) for all plugins.

| Product | Imported source | License |
| --- | --- | --- |
| Livecut Redux | [307e169](https://github.com/seandearnaley/livecut/commit/307e169e360019d9e1d48858fa46cfcfbda548ea) | [Livecut license](../products/livecut-redux/LICENSE) and [credits](../products/livecut-redux/README.md#credits) |
| Tract Form | [c79ada9](https://github.com/seandearnaley/tract-form/commit/c79ada94f102598c0e193e2111a7e82ee5eac73d) | [Tract Form license](../products/tract-form/LICENSE) |
