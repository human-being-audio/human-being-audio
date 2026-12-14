# iPad AUv3 probe

**Diptych's engine and processor build as an iOS AUv3, register with iPadOS in the simulator, load out of process and render audio.** The view is a placeholder, because Visage has no iOS backend. Nothing under `products/` or `cmake/` changed to get here.

Measured on 14 December 2026 with Xcode 27.2, the iOS 27.2 simulator (iPad Pro 11-inch (M5)), CMake 4.5.1 and the studio's pinned JUCE 9.0.6. It is a simulator result: signing, a real device, a real host and memory under iPadOS's limits are not covered.

## Run it

From the repository root, with an iPad simulator booted:

```sh
build=build/ipad-auv3-probe
cmake -S research/ipad-auv3-probe -B "$build" -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build "$build" --target DiptychProbe_Standalone --config Debug -- -sdk iphonesimulator -arch arm64
xcrun simctl install booted "$build/DiptychProbe_artefacts/Debug/Standalone/Diptych.app"

xcrun --sdk iphonesimulator clang++ -std=c++20 -fobjc-arc -target arm64-apple-ios16.0-simulator \
  -framework AVFAudio -framework AudioToolbox -framework CoreAudioKit -framework Foundation \
  research/ipad-auv3-probe/host/render_probe.mm -o "$build/render_probe"
xcrun simctl spawn booted "$build/render_probe" aumf Dpty Hbmu
```

`render_probe` exits 0 only if the Audio Unit returned finite, non-silent audio. A fourth argument keeps it loaded for that many seconds, long enough to read the extension's memory from the Mac with `footprint -p "$(pgrep -f Diptych.appex/Diptych)"`.

## What it measured

| Step | Result |
|---|---|
| Configure | Passed in 42 s. `hba_product_setup`, `hba_require_nonblocking`, `hba_add_juce` and `hba_product` ran unchanged; Apple clang 21 enforces `[[clang::nonblocking]]`. |
| Build | Passed in 24 s with no errors: `Diptych.app` holding `PlugIns/Diptych.appex`, arm64. |
| Registration | iPadOS lists one `aumf` / `Dpty` / `Hbmu` component, "Human Being Audio: Diptych", sandbox safe. |
| Load | Out of process, in its own `Diptych.appex` process, in 0.8 to 1.6 s. |
| What the host sees | 97 parameters, 33 factory presets, 2.2 ms latency, 3.556 s tail. |
| Render | 188 blocks of 256 frames at 48 kHz of noise in: RMS 0.0748, peak 0.342, no non-finite samples. |
| View | The host is given a view controller. In the container app the placeholder fills 834 x 1180 pt on the iPad Pro 11-inch in portrait. |
| Memory | The extension's footprint was 21 MB (peak 22 MB), Debug build, simulator. |

## What it had to work around

- `hba_product` defers `hba_clap_plugins` on every platform. The probe defines an empty `clap_juce_extensions_plugin`, since iOS has no CLAP.
- `hba_plugin_host_headers` links the studio kit, which needs Visage. The probe names the include folders itself and compiles `midi_expression.cpp` and `system_trash.cpp` directly.
- `PluginProcessor.cpp` includes the Visage editor. The probe compiles a verbatim copy of it beside its own `PluginEditor.h`.
- The bundle ID is `com.humanbeingmusic.diptych.probe`, so the extension is `com.humanbeingmusic.diptych.probe.probeAUv3`: JUCE appends the last component and `AUv3`.

## Where Visage stops

The studio's pinned Visage 1.0.0 does not configure for iOS. A scratch project that calls `hba_add_visage()` with the same `-G Xcode -DCMAKE_SYSTEM_NAME=iOS` flags fails at generation: `visage_graphics` links AppKit, which iOS does not have (`APPKIT_LIBRARY` is `NOTFOUND`). Its shader compiler did take Visage's cross-compiling path, a build for the Mac that runs at build time.

## Not covered

- A real iPad, signing and a real host (AUM, Logic Pro for iPad, GarageBand): everything here ran in the simulator.
- The memory limit iPadOS gives an Audio Unit extension, and CPU on iPad hardware.
- The folding phone: the probe was not run on the iPhone Duo simulator.
- The studio's editor: the view is JUCE's generic parameter list.
