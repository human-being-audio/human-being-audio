# Human Being Audio — Monorepo Guide

## Repository Structure
- `studio.json`: canonical catalog of studio products, bundle IDs, plugin codes, and release metadata.
- `cmake/`: shared build infrastructure (`CPM.cmake`, `StudioDependencies.cmake`, `JuceHelperBuilds.cmake` (run by JUCE's `project()`: drops the juceaide and VST3-helper builds a build folder made from another JUCE directory, so an existing folder keeps configuring when JUCE's cache key changes), `StudioHelpers.cmake`, `StudioProject.cmake` (every product's top-level setup: `hba_product_setup`/`hba_product_plugin`/`hba_product_tests`, the `<NS>_BUILD_PLUGIN`/`<NS>_BUILD_TESTS`/`<NS>_INSTALL_PLUGIN` options and `HBA_ENGINE_ONLY`), `StudioProduct.cmake`, `StudioQuality.cmake`, `RunTidy.cmake`, `native-presets.json` (the `engine`, `dev`, `rtsan`, `release` and `ci` configure and build presets every product includes, and the test presets' shared settings, JUnit output included), `native-test-presets.json` (the test and workflow presets of a product whose tests run one at a time; Tract Form and Livecut Redux set `execution.jobs` in their own), `windows-release.ps1`, `with-window-manager.sh`, `macos-build-tools.sh` (Ninja and a cached ccache for the macOS CI jobs), `ubuntu-26.04-packages.txt`, plus `patches/windows/` for the Visage Win32 fixes, `patches/macos/` for the Visage macOS key pass-through and `patches/juce/` (every platform: a CMake script run as JUCE's patch step, as Windows' `patch` cannot apply a hunk to its CRLF sources) for JUCE's VST3 Program parameter, kept non-automatable so Live's 64-parameter count holds).
- `modules/`: shared studio C++ libraries consumed by products:
  - `modules/dsp` (`hba_dsp`): header-only real-time DSP primitives (`adaa.h`, `allpass.h`, `biquad.h`, `character.h`, `comb.h` (the tuned feedback comb the filter primitive plays), `control.h`, `crossover.h`, `curve.h`, `curve_ops.h` (whole-shape curve edits: flip, reverse, mirror, repeat, shift, pencil, line), `denormals.h`, `envelope_curve.h`, `filter.h` (the studio's filter as one primitive: `Filter`, `FilterCoefs`, `FilterSpec`, `FilterRate` and the `FilterInfo` table of all 23 models, each naming its own controls; every product's filters are this one), `filter_response.h` (`FilterResponse`: each model's exact gain and phase at a frequency, what a picture draws and a truth test measures), `freq_shift.h`, `gain.h`, `harmonic_phase.h`, `lane_math.h`, `limiter.h`, `nonblocking.h`, `nonlinear_mod.h` (asymmetric ESP bus saturator, 12-stage ZDF phaser, 3-band tunable cavity, bounded Van der Pol relaxation oscillator-filter, 3D binaural Doppler orbit, and cubic Hermite delay), `note_stack.h`, `oscillator.h`, `oversampling.h`, `pitch.h`, `probe.h` (test-bench sine measurement: a picture's truth test), `hit_grid.h` (a one-shot measured as frequency over time, offline: the hit pictures' ground), `random.h`, `sample_exchange.h`, `spice_drive.h`, `stft.h`, `svf.h`, `svf_response.h` (what an SVF, an LR4 split and a tilt play, as a display draws them), `transient_split.h`, `unison.h`, `va_filter.h`, plus `third_party/hiir`). All audio-path functions are zero-allocation and `[[clang::nonblocking]]` compatible.
  - `modules/core` (`hba_core`): shared serialization, binary export & math primitives (`preset_json.h`, `wav.h`, `smf.h`, `param_math.h`, `note_name.h`), the parameter reference each product's test writes from its table for the website's manual (`param_reference.h`: `products/<product>/docs/parameters.json`), the modulation matrix's routes, scales and sums every engine shares (`modulation.h`: a route's amount, response map and `via`, the second source that scales it), the matrix itself built from a product's parameter and source tables (`matrix.h`: `ModMatrix`, its destinations, routes and sums), the Motion modulators every engine shares (`motion.h`), how values read and are typed (`value_text.h`: units, formatting, parsing), and the JSON of the player's favourites and saved shapes (`user_library.h`).
  - `modules/visage-ui` (`hba_visage_ui`): single embedded Inter font bundle (`hba::ui::fonts`), studio dark-chrome colour tokens, `colour::lerpArgb`/`scaleRgb`, `fontPx` and the `Live` flag (`theme.h`), the shared Visage window/timer host `StudioEditorWindow` (`editor_window.h`), how big an editor is shown (`editor_size.h`: the size menu's steps, the scale it opens at, and `EditorDesign`, a design size that fails to compile unless the editor opens whole on a 1366×768 screen), `linearToDb`, the keyboard-focus ring, and `FocusVisibility` (`controls.h`), TopBar wordmark/preset/AB helpers (`top_bar.h`), shared preset-menu grouping for the Visage and JUCE menus (`preset_menu.h`: `forEachPresetGroup`, `copyABMenuLabel`), accessibility descriptors (`accessible_controls.h`: `ParameterControl`, `ActionControl`, `PresetMenuHost`), the modulation-curve gesture editor (`movement_edit.h`), and the Linux X11 file-drag pointer release (`src/x11_file_drag.cpp`). Editors are built from the kit below.
  - `modules/visage-ui` also builds the **studio kit** (`hba_studio_kit`, namespace `hba::kit`, `include/hba/kit/`), which every editor links: a product implements the runtime `kit::Model` (parameters and modulation sources by index, like JUCE's own parameters; wheel and arrow nudges call its virtual `beginNudge(id)`; `model.h`), shared by every frame through `kit::Context` (scale, clock, the product's light, modulation state; `context.h`), and gets the controls with one hand — `Tape` (engraved scale, ticks it snaps to, rail, typed values, Alt-drag depth, `setLabel` where a control is named by what it does now), `TokenRow`, `Toggle`, `TabRow`, `TextButton`, `EnvGraph`, `Chooser`, `DragPad` (`controls.h`, `pads.h`); the voicing section every instrument shares (`voicing.h`: voice, portamento, glide drawn, bend, octave, quality, and the macro bar's summary that opens it); the response editor (`mapping.h`: each matrix route's own curve, `hba::dsp::MapCurve`, every destination of one source on one axis); `Graph`, a display that is the control (handles that move one or two parameters, live modulation, GPU-drawn `Trace` curves (`setTint` for a second colour), grid and axes; `graph.h`), beside which values sit as compact tapes (`Tape::setCompact`); the modulation gestures (right-click menu on any control, source strip, carrying a source onto a control, overlay; `mod.h`); the macro bar (`macros.h`); matrix page (with a via column where the product's `Model::routesVia()` says its routes can be scaled by a second source), curve editor and shape shelf (`motion.h`); preset library with search, favourites and product-measured fingerprints (`library.h`); top bar (`top_bar.h`); deck pages and their grammar (`page.h`: `display()` the picture in the centre, `valueAt()` its compact values on the right); the one text field (`field.h`); a one-shot's audition pads and WAV drag-out corner (`play.h`); the hit picture — heat map, cached layer, engine-clock playhead (`hit.h`); a place on a drawn surface that the keyboard and a screen reader can reach (`Hotspot`, `hotspot.h`); and `Shell` (window, clock, overlay, off-screen driving; `shell.h`) with the shared harness script language (`script.h`), under `EditorBase`, which every product's `Editor` derives from for what a host drives (attach, size, Linux events, a PNG; `editor.h`). Colours come from `kit::Theme` (ink, near-black, the product's own accent: `oklchArgb(hue)`); text from the kit's type voices (`text.h`); motion from frame-rate-independent easing (`anim.h`). Every product is built on it (Valence, Tract Form, Lineage, Strike Body, Datum, Ligature, Cutline, Torus Glide, Pole Field, Prism Vein, Livecut Redux, Continuum, Bench, Conduit and Diptych); their scripted sessions run as tests (`products/<product>/tests/ui/scripts`).
  - `modules/plugin-host` (`hba_plugin_host`): JUCE host bridge helpers — `StateMailbox<T>` (with `read(fn)`) and `TelemetryChannel<T>`, `VisageSurface`, `StudioPluginEditor`, `StudioAboutPage` & `kitAboutConfig` (`plugin_editor.h`, which also opens the editor at a size that fits the screen and offers the size menu), where that size is kept (`editor_scale.h`: the session's `editorScale` property and the product's size for new instances), `MidiExpressionParser`, `parameters.h` (`makeParameterLayout`, `ParameterSnapshotter`), `render_midi_block.h`, `accessible_controls.h`, `CurveStore<N>`, `RouteStore<Codec>` (the matrix's routes and the macros' names in the session, `route_store.h`), `OfflineWavWorker` (optionally cancellable renders via `RenderCancel`) / `writeTempMidiFile`, `LatestRender` (a thread that renders only the newest request, `latest_render.h`), `preset_bank.h` (`studioUserDirectory`: ~/Music/Human Being Audio/<Product>/<Leaf>), saving a user preset the one way every product does (`preset_save.h`: `writeUserPreset`, which never overwrites unasked and reports why a write failed, and `PresetSaveFlow`, the name / replace-or-rename / error conversation; `preset_save_dialog.h`: `PresetSaveDialog`, that conversation on screen, owned by each `PluginModel`), the player's preset files (`preset_files.h`, no JUCE: sub-folders as categories, rename, import, export and the trash, none overwriting unasked) and the library's actions on them (`preset_library.h`: `PresetLibrary`, which `StudioPluginEditor` wires for every product), the factory bank as the host's program list (`host_programs.h`: `HostPrograms`, in `presets/programs.txt`'s order, and `ProgramRoute`, which makes a host's pick one undo step while the editor is open), `UserLibrary` (favourites and saved shapes on disk, `user_library.h`), `StereoAnalyzerBase`, sidechain bus helpers (`sidechain.h`, `getSidechainPointers(..., inputBus)`), the bus layouts every effect plays and a mono track's input widened onto a stereo output with its sidechain kept (`effect_buses.h`: `isEffectLayoutSupported`, `MonoInputWidener`; `effect_bus_probe.h`: `playMonoToStereo`, the test every effect runs), and OS file drag-out (`external_file_drag.h`).
  - `modules/studio-ui` (`hba_studio_ui`, created by `cmake/StudioProduct.cmake`): `StudioAbout.h`, `StudioHistory.h` (Undo/Redo with per-slot A/B histories, `pushCoalesced` + `parameterTag(id)` coalescing), and the `Product.h.in` identity template.
- `products/`:
  - `tract-form` — Sub-locked neuro bass synthesizer (JUCE 9 + Visage 1.0)
  - `pole-field` — 14-pole Z-plane morphing filterbank (JUCE 9 + Visage 1.0)
  - `cutline` — Eight-lane drum sequencer whose grid is what plays, PLAY performance pad & MIDI slicer (JUCE 9 + Visage 1.0)
  - `torus-glide` — Bar-locked Shepard-Risset & polyphonic chord-bend pitch-manifold synth (JUCE 9 + Visage 1.0)
  - `strike-body` — Phase-locked neuro snare, clap, rim, tom & nonlinear modal percussion synthesizer; kicks are Datum's (JUCE 9 + Visage 1.0)
  - `livecut-redux` — Breakbeat & spectral live slicer (JUCE 9 + Visage 1.0)
  - `datum` — Kick synthesizer with transient import and sidechain alignment (JUCE 9 + Visage 1.0)
  - `lineage` — Reese synthesizer with stereo print generation and stacking (JUCE 9 + Visage 1.0)
  - `prism-vein` — Chord resonator & spectral colour FX: Lattice, Comb, Vocoder & Freeze engines over a mono sub, with Bark auto-tame (JUCE 9 + Visage 1.0)
  - `ligature` — Chord, bass, arp, melody & harmonic bridge generator (JUCE 9 + Visage 1.0)
  - `valence` — Dual-filter HyperSaw & wavetable polyphonic synthesizer with inter-filter ADAA2 saturation (JUCE 9 + Visage 1.0)
  - `continuum` — Optimal-transport spectral geodesics, corpus convolution & giant-FFT time-sculpture FX (JUCE 9 + Visage 1.0)
  - `bench` — Phase-coherent 3-way STN & multiband modular FX workstation with drawable Poly-ADAA2 LUTs (JUCE 9 + Visage 1.0)
  - `conduit` — Cross-track acoustic force-field stereo FX with 24-band Bark carving, stereo-azimuth spectral parting, 0° kick-sub phase lock & lock-free Peer Field Bus
  - `diptych` — Dual filter: any two of the shared filter models in series, parallel, left/right or mid/side, with the modulation matrix (JUCE 9 + Visage 1.0)
  - `coriolis` — 4-node cross-feedback modulation, nonlinear resonance & live audio-morphing space FX with Orbital Morph Arena, Passive Energy Tank & LR4 Sub Shield (JUCE 9 + Visage 1.0)
- `factory/`: Python release packaging (`factory/release/`), verification (`verify_product.py`, `verify_recall.py`), CI/quality tooling (`factory/quality/`), the merge queue's status and alarm (`factory/release/queue_status.py`, which `.github/workflows/queue-watch.yml` runs every 15 minutes), offline audio demo renderer (`factory/showcase/`), and the parameter references' regenerator (`factory/manuals/parameters.py`).
- `research/`: offline studies (the gain study drives the Livecut Redux and Tract Form engines; CI compiles it in the factory job) and the Ligature redesign study.
- `design/`: the studio mark and installer artwork (`design/studio/render-installers.sh`).
- `docs/`: CI timing and audit trackers (`ci-audit-2026-11-30.md`, `project-audit-2026-12-03.md`, `native-pr-timing.md`).
- `.claude/skills/`: the studio's agent skills (`hba-plugin-editor`, `hba-preset-macros`, `hba-product-media`).
- `web/`: Next.js + React website (`https://humanbeingaudio.com`). `npm test` there reads `studio.json`, `products/*/presets`, `products/*/docs/parameters.json` (each plug-in's manual at `/plugins/<slug>/manual`), C++ lines quoted by the Pole Field guide, and `factory/release`, so product changes can break it.

## Real-Time Audio Safety & Compiler Rules
- Every engine `process()` path MUST be zero-allocation, lock-free, syscall-free, and pass Clang `-Wfunction-effects -Werror=function-effects` (`[[clang::nonblocking]]`) plus RealtimeSanitizer (`cmake --workflow --preset rtsan`, Linux only).
- Processor owns Undo/Redo & A/B `hba::studio::History` so history persists across closing/reopening the editor.

## Rules are tests
- The repo's rules are the tests in `factory/quality/test_repo_rules.py`; run `python3 -m unittest discover -s factory/quality`.
- When an agent is corrected, the fix is a check (a rule there, a `static_assert` or a product test) whose failure message says what to do. Guides and skills hold only what can't be checked.
- Comments say why, only where the code can't. No narration, no history.
- Plans, specs and audits go on the HBA ticket and in the PR description; a working copy can sit in the session's scratch folder.

## Merge queue
- A pull request is its author's until it is on `main`. `python3 factory/release/queue_status.py` shows the queue and ends with the verdict and what to do next.
- An open `Merge queue: main is red`, `stalled` or `failing` issue means main or the queue needs someone now; Queue watch closes it when main is green and the queue moves again.
- Cancelling or re-running another agent's run is the owner's call.

## Listening & Audio Spot-Checks
- The `read_file` tool supports native audio understanding on `.wav` (`audio/wav`) and `.mp3` (`audio/mpeg`) files (`.flac` is not supported — convert to a temporary `.wav` in the scratch folder with `ffmpeg` if checking a `.flac` demo).
- When designing or significantly tuning DSP, voicing filters/saturators, crafting presets, or updating web audio demos, feel free to render a short `.wav` via the product's CLI renderer (e.g. `tg-render`) and listen with `read_file` to catch harshness, clicks, mud, or musical balance issues alongside quantitative DSP checks. Use pragmatically where ears help — skip for routine refactors or non-audio work.

## Common Developer Commands
```bash
# Configure, build, and test any CPM/Visage product (fast local dev preset):
cd products/<product>
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev

# Engine-only fast loop (no JUCE/Visage):
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset engine
ctest --preset engine

# Format ONLY changed C++ lines (same paths as CI, which uses clang-format-22 — never full-file format untouched files):
git-clang-format --binary clang-format origin/main -- products modules research factory/showcase \
  ':(exclude,glob)**/third_party/**' ':(exclude,glob)**/libs/**'

# Standalone shared modules unit tests (hba_dsp, hba_core, StudioHistory, the curve gestures of movement_edit.h):
cmake -S modules -B modules/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build modules/build
ctest --test-dir modules/build --output-on-failure

# Generate root compile_commands.json for clangd from whichever dev builds are configured:
python3 factory/quality/native.py editor --available
# Index only a configured engine build for DSP work:
python3 factory/quality/native.py editor --preset engine diptych

# Factory & quality tests:
python3 -m unittest discover -s factory/quality
python3 -m unittest discover -s factory/release
```
