# iPad AUv3 probe

**Diptych runs as an iOS AUv3 with its own editor: in its container app and inside a host, in the iPad simulator, answering one finger.** The editor is the product's, unchanged, drawn by Visage through an iOS backend the studio adds to the pinned Visage 1.0.0 as a patch (`cmake/patches/ios/`). Nothing under `products/` changed.

Measured on 14 December 2026 with Xcode 27.2, the iOS 27.2 simulator (iPad Pro 11-inch (M5)), CMake 4.5.1 and the studio's pinned JUCE 9.0.6. It is a simulator result: signing, a real device, the hosts people use and memory under iPadOS's limits are not covered.

## Run it

From the repository root, with an iPad simulator booted:

```sh
build=build/ipad-auv3-probe
cmake -S research/ipad-auv3-probe -B "$build" -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build "$build" --target DiptychProbe_Standalone --config RelWithDebInfo -- -sdk iphonesimulator -arch arm64
xcrun simctl install booted "$build/DiptychProbe_artefacts/RelWithDebInfo/Standalone/Diptych.app"
xcrun simctl launch booted com.humanbeingmusic.diptych.probe

xcrun --sdk iphonesimulator clang++ -std=c++20 -fobjc-arc -target arm64-apple-ios16.0-simulator \
  -framework AVFAudio -framework AudioToolbox -framework CoreAudioKit -framework Foundation \
  research/ipad-auv3-probe/host/render_probe.mm -o "$build/render_probe"
xcrun simctl spawn booted "$build/render_probe" aumf Dpty Hbmu
```

Build `RelWithDebInfo`, as every studio preset does. A `Debug` build stops at launch on a Visage assertion: the kit's top bar measures text with a font that has no display scale yet, which only a build without `NDEBUG` checks.

`render_probe` exits 0 only if the Audio Unit returned finite, non-silent audio. A fourth argument keeps it loaded for that many seconds.

To see the editor inside a host, build JUCE's own for the simulator and add Diptych from its plug-in list (hold the node, slide to "Show plugin GUI"):

```sh
juce=$(sed -n 's/^JUCE_SOURCE_DIR:STATIC=//p' "$build/CMakeCache.txt")
cmake -S "$juce" -B build/juce-host -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0 -DJUCE_BUILD_EXTRAS=ON
cmake --build build/juce-host --target AudioPluginHost --config Release -- -sdk iphonesimulator -arch arm64
xcrun simctl install booted build/juce-host/extras/AudioPluginHost/AudioPluginHost_artefacts/Release/AudioPluginHost.app
```

## What it measured

| Step | Result |
|---|---|
| Configure | Passed in 55 s from an empty build folder, which includes building Visage's shader compiler for the Mac. |
| Build | Passed in 77 s with no errors: `Diptych.app` (25 MB) holding `PlugIns/Diptych.appex` (12 MB), arm64. |
| The editor in the app | Diptych's editor, whole, at the largest size that fits: 65 % in portrait (834 pt wide), 95 % in landscape (1210 pt). |
| One finger | A tap set the circuit to Parallel and lit Undo. A drag moved filter 1's handle from 1.20 kHz and 30 % to 371 Hz and 44 %, the tapes and both pictures following. The preset library opened and a tap loaded Hot Ladder. |
| Rotation, background | The editor refitted on rotation. Sent to the background and brought back, it drew again and took the next drag. |
| Shaders | Compiled from source the first time the editor opens after an install: 47 in 2.6 s in the app, 52 in 2.4 s in the extension. A later launch compiled none: Metal keeps them. |
| The Audio Unit | Registered as `aumf` / `Dpty` / `Hbmu`; loaded out of process in 3.8 s the first time and 1.3 s after; 97 parameters, 33 factory presets, 2.2 ms latency, 3.556 s tail; 188 blocks of 256 frames at 48 kHz rendered with RMS 0.0748, peak 0.342, no non-finite samples. |
| The editor in a host | The editor names its design size and JUCE's AudioPluginHost fitted its window to the screen: 88 % in landscape. A tap and a drag reached the editor through the extension, with two instances in the graph. Closed and opened twice, the extension kept one process and wrote no crash report. |
| Memory | The extension's footprint with its editor open was 30 MB; the app's was 33 MB (peak 48 MB). Simulator figures: on a device the GPU's textures count too. |
| macOS | Diptych and Halide build from this branch and pass their tests (146 and 91); the modules suite passes (340). |

## What the shared code gained

- `cmake/patches/ios/visage-1.0.0-ios.patch`: the backend. `WindowIos` is an `MTKView` inside the host's `UIView`; one finger is the left mouse button, entering where it lands and leaving when it lifts; a cancelled touch ends the press as cancelled; drawing stops while the app or the extension's host is in the background. Visage's Metal renderer needed its AppKit calls and its device observer guarded, and its present pacing left out in the simulator, whose drawables report no presented time.
- `hba_add_visage` applies that patch on iOS and builds Visage's shader compiler for the Mac at configure time from the pinned glslang and SPIRV-Cross, as JUCE builds juceaide. Shaders ship as Metal source there, not a precompiled library, because one Xcode project builds for the device and the simulator.
- `VisageSurface` on iOS is a `juce::UIViewComponent` (`modules/plugin-host/src/IosSurface.mm`).
- `StudioPluginEditor` on iOS asks for its design size, takes whatever area the app or host gives it and shows the design whole in the middle (`hba::ui::fittedExtent`). Its fixed aspect ratio and size limits are desktop only: JUCE's AUv3 wrapper offers a host only the view sizes an editor's limits accept.
- No CLAP on iOS: `hba_add_plugin_modules` and `hba_product` leave it out.

The probe itself adds the product's `core`, `engine` and `ui` folders and compiles its four plug-in sources. Its bundle ID is `com.humanbeingmusic.diptych.probe`, so no simulator or device holds it as the product.

## Not covered

- A real iPad, signing, and the hosts people use (AUM, Logic Pro for iPad, GarageBand).
- More than one finger, press-and-hold for the right-click menus, scrolling, and typing: there is no keyboard, so the search field and typed values do nothing yet.
- A cancelled touch, which the simulator gave no way to cause, and a host that sizes the view to nothing.
- A layout for touch. The desktop design is shown whole, so at 65 % its small text is small. Safe areas and the size menu are untouched.
- The folding phone: the probe was not run on the iPhone Duo simulator.
- A precompiled shader library for the device, which would take the first-open compile away.
- Windows and Linux builds of the changed shared headers: only macOS was built here.
