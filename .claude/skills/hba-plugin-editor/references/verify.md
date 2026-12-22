# Build, drive, look, review

Commands run from `products/<product>` unless noted. Valence names are used; other products have the same presets
and their own namespace (`TF_`, `PV_`, `CL_`… — the `hba_product_setup(<NS>)` argument in each product's
`CMakeLists.txt`).

## Build, test, install

```bash
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" -DVL_INSTALL_PLUGIN=ON   # once; ON copies VST3/AU on build
cmake --build --preset dev                 # full build (installs when configured to)
cmake --build --preset dev --target vl-ui-snapshot   # just the harness, no install
ctest --preset dev                         # plugin + core tests
cmake --build --preset engine && ctest --preset engine   # engine with -Wfunction-effects (real-time check)
```

A new source file goes in `ui/CMakeLists.txt` (the build reconfigures itself); presets are globbed with
`CONFIGURE_DEPENDS`, so a new or edited preset JSON is picked up by the next build. The realtime-sanitizer preset
runs in CI only. Live keeps the plug-in binary it loaded — after an
install, ask the founder to restart Live. Validators: `auval -strict -v <type> <pluginCode> <manufacturerCode>` (codes in
`studio.json`; the type is `aumu` for an instrument, `aumf` for an effect and `aumi` for a MIDI
effect such as Cutline, or read it from the built component as `release.yml` does:
`plutil -extract AudioComponents.0.type raw -o - <component>/Contents/Info.plist`), and pluginval in CI.

## Drive the editor off-screen

The harness opens the real editor windowless, runs a script, and captures frames:

```bash
./build/dev/ui/vl-ui-snapshot --script tests/ui/scripts/foo.txt presets/01-asym-reese-monolith.json --display-scale 2
```

Passing a preset file loads it and the whole bank beside it (needed for library tests). `--display-scale S` draws
on a display of that scale: 1 unless asked, whatever the Mac's screen, so a run here plays as CI's does; 2 draws as a
Retina display does, and 1.25 or 1.5 as Windows at 125 % or 150 %. Look at a page at 2, and play a new script at 1,
1.5 and 2 before relying on it: a click near a control's edge can land outside it at another scale (click the
centre). The `assertions` workflow plays every script at 1 and at 2. Script commands, one per
line, coordinates in design pixels (1280×800):

| command | does |
|---|---|
| `focus F [TAB]` | show a deck page. Valence: 0 source, 1 filter 1, 2 saturate, 3 filter 2, 4 space, 5 output, 6 motion (tab 0–5: env A, env F, LFO 1, LFO 2, matrix, responses), 7 library. Tract Form: 0–7 the stations, 8 motion (tab 0–5 modulators, 6 matrix, 7 responses), 9 library. |
| `move/down/drag/up X Y`, `dbl X Y`, `wheel X Y D`, `hover X Y [MS]` | pointer events and timed hover (tooltips) |
| `shift 0/1`, `alt 0/1`, `right 0/1` | modifiers / right button for the events that follow |
| `key NAME` | key press (`F2`, `Delete`, `Backspace`, `Return`, `Escape`, `Tab`, `Space`, `Left`/`Right`/`Up`/`Down`) |
| `choose OPTION`, `offers OPTION`, `greyed OPTION`, `lacks OPTION`, `marked OPTION`, `dismiss` | inspect, pick from, or dismiss the open popup menu; `marked` fails unless the menu ticks that option as the one chosen |
| `type TEXT` | types into the open text field (or the first visible one) and presses Return |
| `cc CC VALUE` | deliver a MIDI CC message (MIDI learn testing) |
| `param KEY VALUE`, `print KEY` | set / print a parameter |
| `expect KEY VALUE [TOL]` | fail the script unless KEY holds VALUE: a parameter's key, or a route's `route.N.amount`, `.source`, `.dest`, `.points` (its response's breakpoints), `.at.X` (its response at X across); a drawn curve's `curve.N.points`, `.played`, `.at.X`; `shapes.user`, `shapes.favourites`; `presets.*`, `tip.*`, `learn.*`, `render`, `mpe` — N counts from 1. A product adds keys of its own through `ScriptHooks::value` |
| `note on/off`, `tick N`, `wait MS`, `time N`, `still N` | sound, advance frames, wait for workers, measure ms per frame, fail if any of N idle frames redraws (naming what did), counted once the library has drawn every fingerprint |
| `size PERCENT` | show the editor at that size, as the size menu does (`size 80`: what a 1366×768 screen opens); coordinates stay in design pixels |
| `shot FILE` | capture a PNG: 1280×800 at 100 % on a display of 1, 2560×1600 at `--display-scale 2` |

It prints `gestures open at end: N` and exits non-zero if N > 0. The language is the kit's (`hba/kit/script.h`,
run by `hba::kit::runScript` over the kit `Shell`), so every kit product's harness speaks it. Keep the scripts in
`tests/ui/scripts/`: each is registered as a ctest case run with `--no-shots` (it still draws every `shot`, but
encoding PNGs is the slow part), so the gestures you built stay tested. Run one with shots to look at it. The harness exercises kit keys and popup menus off-screen; OS/DAW-level native key pass-through and host window interactions still need a check in Live.

Working out coordinates for a script: the deck starts at y = 467 (the stage above it at 56, the macro bar at
748); a deck page's own coordinates are design pixels from there. A `Graph`'s plot is its bounds less its
insets; a curve editor's value maps as `y = top + height * (1 - v) / 2`. Print values first (`print`), then
turn them into `expect` lines — a script that only prints proves nothing.

Checks worth a script each:
- **Frozen pictures**: `note on`, `tick 5`, `shot a`, `tick 23`, `shot b`; crop the picture from both and
  compare bytes — a display that draws modulated values must differ.
- **Idle cost**: `note off`, `tick 30`, `time 120` — milliseconds per frame with nothing sounding (Tract Form
  ~0.05 ms, Valence ~0.3 ms). Hidden pages must cost nothing (`isDrawing()`).

## Look at the result

```bash
magick shots/x.png -crop 1300x420+700+940 +repage -resize 60% x-crop.png   # the area that changed
magick montage a.png b.png -tile 1x2 -geometry +0+6 -background '#333' sheet.png
```

Read the crops at full size; check alignment, clipping and truncated text (long preset names, headings in
narrow layouts). For a real window, launch the standalone and capture it with `screencapture -x -o -l <windowid>`
(get the id from `CGWindowListCopyWindowInfo`; System Events scripting is not permitted here).

## Installing for the founder

- Tract Form: `tools/scripts/install.sh build/dev` (copies, re-signs ad hoc, makes the system forget the old
  Audio Unit). Every product can install itself on build when configured with `-D<NS>_INSTALL_PLUGIN=ON`
  (`cmake/StudioProject.cmake`; Valence `VL_`, Strike Body `SB_` — the namespace is the `hba_product_setup(<NS>)`
  argument in the product's `CMakeLists.txt`).
- Install only what passes the tests and pluginval (`/Applications/pluginval.app/Contents/MacOS/pluginval
  --strictness-level 10 --validate-in-process --validate "<path>.vst3"`).
- A root-owned copy in `/Library/Audio/Plug-Ins/{VST3,Components}` shadows the user's install of the same
  plug-in: check `ls -la` there and `auval -a | grep <code>` (one registration). Removing it needs `sudo`, which
  only the founder can run — give the exact `sudo mv … ~/Desktop/` command.
- Then ask them to restart Live; if Live still shows the old one, Option-click Rescan in Settings → Plug-ins.

## Format and CI parity

Format only the lines you changed — CI runs `git-clang-format` over changed lines in C++ **and JSON** (presets):

CI's formatter is clang-format 22 (Homebrew `llvm@22` here; Xcode's `xcrun clang-format` is an older version and
formats differently, so don't use it for CI parity). Diff against `HEAD` for uncommitted work, against the
branch's base (`origin/main`) for committed work, as CI does:

```bash
LLVM=$(brew --prefix llvm@22)/bin
python3 $LLVM/git-clang-format --binary $LLVM/clang-format --force HEAD -- products modules research factory/showcase
$LLVM/clang-format -i <new untracked files>                                  # new files whole
python3 $LLVM/git-clang-format --binary $LLVM/clang-format --diff HEAD -- products modules research factory/showcase   # clean?
```

Other products' tests exercise the shared modules — run a search for their tests of anything shared you touched
(`grep -rn <symbol> products/*/tests`). A product's engine and presets are also read by
`factory/showcase/clips_<product>.cpp` (CI builds it against the nine `SHOWCASE_PRODUCTS` engines: `cmake -S factory/showcase -B
factory/showcase/build -G Ninja -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"`) and by the website's `npm test` in `web/`.
Transient CI failures (a dependency download returning HTTP 618) are not code problems; the next push re-runs them.

## The review brief

Before handing over, give an independent subagent (read-only: no edits, builds or runs) the diff and a brief
that states what changed, the rules (gestures, undo, idle repaint, real-time, shared modules), and pointed
questions: gesture balance on every path (second button, destruction, cancel), undo granularity, stale indices
after a preset/undo replaced data under an open menu, idle repaint keys, state compatibility, Windows, other
products using a changed shared module, and "tests passing for the wrong reason".
Ask for severity, file:line, a concrete scenario and a fix, plus a "checked, no issue" list. Fix every real
finding, re-run everything, and report what it found.
