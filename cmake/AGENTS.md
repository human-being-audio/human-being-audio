# The shared build

What `cmake/` holds.

- `CPM.cmake`
- `StudioDependencies.cmake` (every dependency pinned by digest, clap-juce-extensions and the CLAP SDK it wraps included)
- `JuceHelperBuilds.cmake` (run by JUCE's `project()`: drops the juceaide and VST3-helper builds a build folder made from another JUCE directory, so an existing folder keeps configuring when JUCE's cache key changes)
- `StudioHelpers.cmake`
- `StudioProject.cmake` (every product's top-level setup: `hba_product_setup`, which also links the C and C++ runtimes statically on Windows, `hba_product_plugin`/`hba_product_tests`, the `<NS>_BUILD_PLUGIN`/`<NS>_BUILD_TESTS`/`<NS>_INSTALL_PLUGIN` options and `HBA_ENGINE_ONLY`, and `editor-harness`, the product's `<ns>-ui-snapshot` as the one target the `assertions` preset builds)
- `StudioProduct.cmake`:
  - `hba_product`
  - `hba_companion`, which gives a product in development a second plug-in, named in `studio.json`, that opens no Visage editor
  - `hba_clap_plugins`, which wraps each plug-in in a CLAP beside its VST3 and Audio Unit, on every platform but iOS: JUCE builds no CLAP
  - `hba_standalone_devices`, which gives every Linux app JACK beside ALSA, opening libjack only where it is installed, and GPL-3.0 Windows apps (Livecut Redux) ASIO beside WASAPI and DirectSound (non-GPL Windows standalone apps use WASAPI and DirectSound without linking the ASIO SDK)
  - `HBA_AAX`, off by default and in CI, which adds an unsigned AAX on macOS and Windows: each plug-in lists `${HBA_aax_format}` last in its FORMATS beside its `AAX_CATEGORY`, every AAX reports `studio.json`'s `aaxManufacturerCode` and offers no multi-mono, no instrument's AAX registers for AudioSuite, and [the AAX workflow](../factory/release/README.md#build-aax-for-pro-tools-developer) builds and checks each bundle with control surface pages from its parameter reference
- `include/studio/Product.h` and `Product.cpp.in` (the product's identity: a header every product shares, whose values `hba_product` compiles into the product's `hba_studio_ui` target beside the studio mark its About page draws, so a file that reads them is one compile for all products)
- `StudioQuality.cmake`
- `realtime/` (what `hba_realtime_suite` adds to every RealtimeSanitizer suite: `library_inline.h` and `nested_watch.cpp`, which make watching cheaper and watch no less, and `WatchTests.cpp`, which fails where the sanitizer would let a blocking call pass)
- `RunTidy.cmake`
- `VisageClasses.cmake` and `CheckVisageClasses.cmake` (the Visage Objective-C classes each product renames with its own prefix on macOS, and the test that a built bundle holds no other)
- `native-presets.json` (the `engine`, `dev`, `rtsan`, `release` and `ci` configure and build presets every product includes, `assertions`, the one build without `NDEBUG`, which is what compiles Visage's assertions in, and the test presets' shared settings, JUnit output and the 60 s a test may run included)
- `test-budget/` (`allowance.json`: the tests that may run longer, each with its seconds and why; `hba_product_tests` reads it after every test is defined; and the tests' home, an empty folder in the build in place of the developer's, except on Windows)
- `native-test-presets.json` (every product's test and workflow presets: its tests run four at a time, and one that measures elapsed time is discovered `RUN_SERIAL`; `cmake --workflow --preset assertions` plays the editor's scripted sessions with assertions on, at a display's scale of 1 and, as `assertions-2x`, of 2, and the Ubuntu job builds and plays Diptych's)
- `windows-release.ps1`
- `with-window-manager.sh`
- `macos-build-tools.sh` (Ninja and a cached ccache for the macOS CI jobs)
- `apt-install.sh` (the Linux CI jobs' package install, which cuts off a hung download and tries again, and never the install itself; the Ubuntu, RealtimeSanitizer and modules jobs run it through `.github/actions/apt-packages`, from main's cache of the packages)
- `queue-guard.sh` (a merge-queue build ends itself once the queue has dropped it)
- `ubuntu-26.04-packages.txt`
- `patches/visage/` (every platform) for emoji in a name, which keep their own colours whatever the text's
- `patches/windows/` for the Visage Win32 fixes
- `patches/macos/` for the Visage macOS key pass-through, and for characters the embedded fonts lack, drawn in the text's colour (iOS's too)
- `patches/ios/` for the studio's iOS backend for Visage, which has none: a Metal view inside the host's UIView that hands its fingers to the studio's touch rules and shows the system keyboard while a text field takes typing, keeping the field above it, applied on iOS only, where `hba_add_visage` also builds Visage's shader compiler for the Mac that is building
- `patches/juce/` (every platform: CMake scripts run as a patch step, as Windows' `patch` cannot apply a hunk to its CRLF sources) for JUCE's VST3 Program parameter, kept non-automatable so preset selection stays separate from automation, JUCE's AUv3 reset, which resets the processor so a host's transport stop silences it, and for clap-juce-extensions, which reads a host's typed value as UTF-8, plays each block under JUCE's callback lock as the VST3 and AU wrappers do, and reports an infinite tail as CLAP's `INT32_MAX`
