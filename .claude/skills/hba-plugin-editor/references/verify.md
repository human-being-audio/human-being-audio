# Build, drive, look, review

Commands run from `products/<product>` unless noted. Valence names are used; other products have the same presets
and their own namespace (`TF_`, `PV_`, `CL_`… — see `studio.json`).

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
install, ask the founder to restart Live. Validators: `auval -v aumu <pluginCode> <manufacturerCode>` (codes in
`studio.json`), and pluginval in CI.

## Drive the editor off-screen

The harness opens the real editor windowless, runs a script, and captures frames:

```bash
./build/dev/ui/vl-ui-snapshot --script shots/foo.txt presets/01-asym-reese-monolith.json
```

Passing a preset file loads it and the whole bank beside it (needed for library tests). Script commands, one per
line, coordinates in design pixels (1280×800):

| command | does |
|---|---|
| `focus F [TAB]` | show a deck page (0 source, 1 filter 1, 2 saturate, 3 filter 2, 4 space, 5 output, 6 motion, 7 library) |
| `move/down/drag/up X Y`, `dbl X Y`, `wheel X Y D` | pointer events |
| `shift 0/1`, `alt 0/1`, `right 0/1` | modifiers / right button for the events that follow |
| `type TEXT` | types into the open text field (or the first visible one) and presses Return |
| `param KEY VALUE`, `print KEY` | set / print a parameter |
| `note on/off`, `tick N`, `wait MS`, `time N` | sound, advance frames, wait for workers, measure ms per frame |
| `shot FILE` | capture a 2560×1600 PNG |

It prints `gestures open at end: N` and exits non-zero if N > 0. The language is the kit's (`hba/kit/script.h`,
run by `hba::kit::runScript` over the kit `Shell`), so every kit product's harness speaks it. Keep the scripts in
`tests/ui/scripts/`: each is registered as a ctest case run with `--no-shots` (it still draws every `shot`, but
encoding PNGs is the slow part), so the gestures you built stay tested. Run one with shots to look at it. The harness cannot deliver
native key events or open popup menus for picking — test menu actions in Live, and say so.

## Look at the result

```bash
magick shots/x.png -crop 1300x420+700+940 +repage -resize 60% x-crop.png   # the area that changed
magick montage a.png b.png -tile 1x2 -geometry +0+6 -background '#333' sheet.png
```

Read the crops at full size; check alignment, clipping and truncated text (long preset names, headings in
narrow layouts). For a real window, launch the standalone and capture it with `screencapture -x -o -l <windowid>`
(get the id from `CGWindowListCopyWindowInfo`; System Events scripting is not permitted here).

## Format and CI parity

Format only the lines you changed — CI runs `git-clang-format` over changed lines in C++ **and JSON** (presets):

```bash
xcrun clang-format --style=file:<repo>/.clang-format -i <new files>
# files that exist on main: one --lines=a:b per hunk of `git diff -U0`
```

CI pitfalls that broke the Valence PR: the Windows build (clang with the MSVC runtime) rejects deprecated CRT
calls (`getenv`, `sscanf`; use `juce::SystemStats::getEnvironmentVariable`, `std::from_chars`); a removed block
leaving two blank lines; JSON written on one line where clang-format expands it. Other products' tests exercise
the shared modules — run a search for their tests of anything shared you touched
(`grep -rn <symbol> products/*/tests`). Transient CI failures (a dependency download returning HTTP 618) are
not code problems; the next push re-runs them.

## The review brief

Before handing over, give an independent subagent (read-only: no edits, builds or runs) the diff and a brief
that states what changed, the rules (gestures, undo, idle repaint, real-time, warnings, Windows CRT, shared
modules), and pointed questions: gesture balance on every path (second button, destruction, cancel), undo
granularity, stale indices after a preset/undo replaced data under an open menu, idle repaint keys, state
compatibility, Windows, other products using a changed shared module, and "tests passing for the wrong reason".
Ask for severity, file:line, a concrete scenario and a fix, plus a "checked, no issue" list. Fix every real
finding, re-run everything, and report what it found.
