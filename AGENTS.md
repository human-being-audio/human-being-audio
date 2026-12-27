# Human Being Audio — Monorepo Guide

## Rule Zero — Originality by Design

**Invent first. Engineer meticulously. Make it worth hearing.**

Before recommending a new product, apply [Rule Zero](docs/PRODUCT.md#rule-zero). Name the original contribution, compare it with the strongest alternatives and explain what it gives anyone who works by ear. If the difference cannot justify a separate product, recommend a preset, an existing product change, a shared capability, further research or stopping.

## Which principles to read

Read each guide that matches the decision before proposing, implementing or reviewing a change. Keep existing-product work focused on the request.

| When the work involves | Read | What to do |
| --- | --- | --- |
| A product idea, major feature, comparison, product claim or change of stage | [Product](docs/PRODUCT.md) | For new products and major features, put the [one-page brief](docs/HBA-Product-Brief.md) in the ticket or design discussion. |
| Voicing, presets, macros, controls, modulation, editor layout, accessibility or input devices | [Design](docs/DESIGN.md) | For interaction changes, run the relevant [playability checks](docs/DESIGN.md#the-playability-test) and report untested devices and hosts. |
| Import, export, saved state, network access, credentials, customer data, dependencies, CI permissions or distribution | [Security](docs/SECURITY.md) | Identify what can be read, written or sent. Check what happens on refusal or interruption. |
| DSP, real-time work, host integration, recall, shared code, performance, tests or build changes | [Engineering](docs/ENGINEERING.md) | Identify the behaviour to preserve and verify it on the affected paths. Separate measurements, listening judgments and untested claims. |

## Cross-platform testing

For native Windows, Linux or RealtimeSanitizer checks, use the [side-machine workflow](.claude/skills/hba-side-machines/SKILL.md). From the Mac Studio, run the relevant tests over SSH on `desktop-530k0jr` and `sean-ubuntu` alongside the Mac checks. Verify the tested revision on each host. For requested Codex delegation, see [remote Codex sessions](.claude/skills/hba-side-machines/references/codex.md).

## Repository Structure
- `studio.json`: canonical catalog of studio products, bundle IDs, plugin codes, and release metadata, with the retired products in its `archive`; Python reads it through `factory/catalog.py`.
- `cmake/`: shared build infrastructure:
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
    - `HBA_AAX`, off by default and in CI, which adds an unsigned AAX on macOS and Windows: each plug-in lists `${HBA_aax_format}` last in its FORMATS beside its `AAX_CATEGORY`, every AAX reports `studio.json`'s `aaxManufacturerCode` and offers no multi-mono, no instrument's AAX registers for AudioSuite, and [the AAX workflow](factory/release/README.md#build-aax-for-pro-tools-developer) builds and checks each bundle with control surface pages from its parameter reference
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
- `modules/`: shared studio C++ libraries consumed by products:
  - `modules/dsp` (`hba_dsp`): header-only real-time DSP primitives:
    - `adaa.h`
    - `analytic_bank.h` (band-limited additive partials)
    - `adsr.h` (the synths' ADSR: one-pole stages toward their own targets, a retrigger rising from where the note is; each product keeps its own rates and `AdsrShape`)
    - `allpass.h`
    - `ballistic.h`
    - `band_spectrum.h` (`BandSpectrum`: the log-spaced spectrum an effect's editor draws, measured the same in the open plug-in's analyser and the off-screen harness)
    - `bark_bands.h`
    - `bark_masking.h`
    - `biquad.h`
    - `character.h`
    - `comb.h` (the tuned feedback comb the filter primitive plays)
    - `control.h`
    - `crossover.h`
    - `curve.h`
    - `curve_ops.h` (whole-shape curve edits: flip, reverse, mirror, repeat, shift, pencil, line)
    - `denormals.h`
    - `dual_filter.h`, `dual_response.h`, `dual_shaper.h`, `ensemble_space.h` and `log_spectrum.h` (Nitride and HBA-3X12 share the dual filters and their responses, drive, stereo space and analysis)
    - `envelope_curve.h`
    - `extrema_ola.h`
    - `filter.h` (the studio's filter as one primitive: `Filter`, `FilterCoefs`, `FilterSpec`, `FilterRate` and the `FilterInfo` table of all 23 models, each naming its own controls; every product's filters are this one)
    - `filter_response.h` (`FilterResponse`: each model's exact gain and phase at a frequency, what a picture draws and a truth test measures, and `loopTau`, how slowly a Vari's or Stagger 5's loop rings, read on a `LoopGrid` that settings at one rate share)
    - `freq_shift.h`
    - `gain.h`
    - `harmonic_phase.h`
    - `lane_math.h` (shared Motion clocks, phase integration and edit transitions)
    - `last_value.h` (`LastValue`: a law's last answer, worked out again only when a number it is given changes)
    - `limiter.h`
    - `loop_math.h` (`hba::dsp::loop`: powers, sines and magnitudes without a branch or a library call, for loops over a spectrum's bins that must vectorise)
    - `nonblocking.h`
    - `nonlinear_mod.h` (asymmetric ESP bus saturator, 12-stage ZDF phaser, 3-band tunable cavity, bounded Van der Pol relaxation oscillator-filter, 3D binaural Doppler orbit, and cubic Hermite delay)
    - `member_notes.h` (MPE member and last-note priority, overlapping zone and member sustain with `MemberPedals`, `ExpressiveChord` for per-finger resonance and spectral targets, and `KeyPressures` for unison notes)
    - `modal.h` (the eigenfrequency ratios, weights and nodal orders of six struck bodies, 24 modes each: Strike Body's shell and Cutline's Resonator)
    - `note_stack.h` (`NoteStack`, the notes held in order, and `HeldKeys`, which every effect with a key plays: each key and the set of channels holding it, up once the last lets go)
    - `oscillator.h`
    - `oversampling.h`
    - `picture_grid.h` (how many points an editor draws a filter response with, and where each reads a comb, the response's `pictureRead`, so its teeth stand at their height)
    - `pitch.h`
    - `probe.h` (test-bench measurement, a settled sine a frequency or one impulse response for them all: a picture's truth test)
    - `hit_grid.h` (a one-shot measured as frequency over time, offline: the hit pictures' ground)
    - `random.h`
    - `sample_exchange.h` (bounded sample publication, including Kymogram’s stereo imports and their analysis)
    - `sample_view.h` (`SampleView`, `SampleHead`, `LoopSpan` and the calls every sample engine shares: `prepare`, then nonblocking `start`, `render` and `report`; `kSampleCrossSeconds`, the crossover every engine's moves take, and `kPingPongTurn`, where a ping-pong loop turns: half a frame inside each end, for reads and heads alike)
    - `sample_reader.h` (`SampleReader`: a stored file read at any rate through a Kaiser sinc of 12, 8 or 4 taps a side chosen by rate, with octave levels for reads far above it, never past a cut or a loop; a loop between frames read at its seam as the unlooped file does, the continuations past both bounds settled together where the loop fills its region; `SeamScope`, a call's seam taps kept for every read)
    - `sample_onsets.h` (`OnsetFinder`, the onsets a hit's attack is read from, answered whole for any range forward or backward, a held low wave's own edges left out, and the attack's lead, hold and fade)
    - `song_loop.h` (`SongLoop`: the loop a host says its song is going round, and which pass of it a position counted on from a block's start is in)
    - `spectral_envelope.h` (a frame's Bark-band spectral envelope, which Formant moves)
    - `grain_law.h` and `grain_engine.h` (`GrainEngine`, Granular: grains read around a moving head, the four Tapers, up to eight taps, a hit's attack read as the file has it and peaking near where Taps 1 plays it at any Taps and Spacing (`grainTapAttackPeak`, its copies on shared tracks); a voice's budget, `grainWorkAllowance`, which thins the quietest taps and is lifted by `Params::budget = false` for a render with no deadline; the report's grains with their place in the window, taper and gain, each tap's density and whether it is `waiting`, `grainTapShare`)
    - `spectral_law.h` and `spectral_engine.h` (`SpectralEngine`, Spectral: a peak-locked phase vocoder over the stored file whose hits keep their attacks; Low, High, Comb, Sift, Blur, Fill and Formant; frames made at 48 kHz at every rate)
    - `partial_lanes.h` (the additive bank's oscillators: groups of eight ramped sines in SIMD, band-limited near Nyquist, added into the output)
    - `partial_model.h` (a file analysed offline into partials, Bark-band noise and onsets: `analysePartials` on a worker thread, deterministic and cancellable, its window chosen from the measured partial spacing; `PartialView`, the model with the file it came from)
    - `partial_law.h` (`PartialParams` and the law Partials, Wobble, Odd/Even, Inharmonic, Shift, Noise and Formant follow; `partialPicture`, what a picture draws of it)
    - `partial_engine.h` (`PartialEngine`, Additive: the model played at any speed, backward and stopped, each hit's attack read as the file has it, kept to its bounds and the loop)
    - `scattering.h`
    - `spice_drive.h`
    - `stft.h` (`RealFft`; `FrameAnalysis`, a signal's spectrum every quarter window, its transform begun as the samples come in; `StereoStft`, both ways)
    - `stn.h` (a sine, transient and noise split: `stnMedians`, its two median filters, and `stnMasks`, each bin's three shares)
    - `svf.h`
    - `svf_response.h` (what an SVF, an LR4 split and a tilt play, as a display draws them)
    - `tilt.h` (the first-order tilt pivoted at 1 kHz: `TiltCoefs`, `TiltState`)
    - `transient_split.h`
    - `triangular_shaper.h` (centred integration of a drawn transfer curve)
    - `transport_run.h` (`TransportRun`: whether the host's position moved on as its tempo says or jumped, allowing for a tempo change inside the block that ended, whose real length each engine's `Transport::blockSeconds` gives it)
    - `tuning.h` (`TuningTable`: per-key Hz, MIDI pitch, unmapped flags, and A4 reference scaling for microtuning)
    - `unison.h`
    - `va_filter.h`
    - `voice_allocator.h` (`chooseVoice`: the voice a note takes, the one already playing it, else a free one, else the cheapest to steal by the product's own cost)
    - `wdf.h`
    - `third_party/hiir`
    - All audio-path functions are zero-allocation and `[[clang::nonblocking]]` compatible.
  - `modules/core` (`hba_core`):
    - shared serialization, binary export & math primitives:
      - `preset_json.h`, and `renamed_name.h` (the names a release changed, without the JSON library)
      - `preset_codec.h` (`PresetCodec<Traits>`: a product's presets and session state on `preset_json.h`, its studio, schema or flat layout declared in its traits, with `cleanFloat` and fixed-decimal rounding)
      - `preset_order.h` (the order of factory presets in the plug-in and the snapshot editor, with `InitFirst`, `CategoryOrder`, `snapshotBank` and `stepPresetIndex`)
      - `preset_canon.h`
      - `hash.h`
      - `wav.h`
      - `smf.h`
      - `drum_map.h` (Cutline and Afterbar kit layouts, pad names, GM output assignments and the way back in: `origin`, each kit key's GM hit, and `Map::input`)
      - `automation.h` (host automation eligibility, independent of the featured controller banks) and `depth_controls.h` (a matrix route's identity, and the instance's assignments of route amounts to host parameters)
      - `param_math.h`
      - `param_help.h`
      - `note_name.h`
      - `scala.h` (Scala `.scl` / `.kbm` parser, `TuningTable` builder, and A4 reference pitch formatter)
    - the Undo/Redo every processor owns (`history.h`: `History`, with per-slot A/B histories and `pushCoalesced` + `parameterTag(id)` coalescing)
    - the parameter reference each product's test writes from its table for the website's manual (`param_reference.h`: `products/<product>/docs/parameters.json`)
    - the modulation matrix's routes, scales and sums every engine shares (`modulation.h`: a route's amount, response map and `via`, the second source that scales it)
    - the matrix itself built from a product's parameter and source tables (`matrix.h`: `ModMatrix`, its destinations, routes and sums, and `ends`, the parameters with every route at either end of its travel, which a reported tail covers; its optional last argument is the destination index, `std::uint8_t` unless a product's table has more than 256 destinations, as Kindred's has)
    - the Motion modulators every engine shares (`motion.h`: `modConfigs`, `modTime`, `liveModConfigs`, and `runModulators`, with or without a `Motion` scale parameter)
    - a Motion lane's parameter rows, written once for every product's table (`lane_params.h`: `laneRows`, whose Swing and Free-rate ranges come from `lane_math.h`, and `joinRows`)
    - the rows Granular, Spectral and Additive read, written once for every product's table as `lane_params.h` writes Motion's (`sample_engine_params.h`: `SampleField`, `sampleRows`, `kPartialLimit`; Kindred's pads and Kymogram's voices)
    - how values read and are typed (`value_text.h`: units, formatting, parsing)
    - the Quality step a bounce plays at (`render_quality.h`)
    - the JSON of the player's favourites and saved shapes (`user_library.h`), and what the kit shows of them (`user_library_types.h`, without the JSON library)
    - Mutate's variation drawn from the shares a product's table marks and pulled back until it plays within the level limit (`mutate.h`: `drawMutation`, `mutateWithinLevel`, `measureLevel`, `kMutateMaxRiseDb`)
    - MIDI learn's table, which controller moves which host parameter, decided on the audio thread through atomics alone (`midi_learn.h`: `MidiLearn`, the controllers and parameters never learned and why)
    - the bass-and-drums material Diptych's and Pole Field's renderers play and their library prints are measured over (`test_signals.h`)
    - What the products' tests share and no plug-in ships is `hba_core_testing`, under `modules/core/testing/include`:
      - the test executable’s heap counter (`hba/core/test/allocations.h`: `Allocations`, linked only through `hba_allocation_probe`)
      - the four tests every product runs over its parameter table and its factory presets' numbers (`hba/core/test/parameter_reference.h`: a `ParameterTable` named in `HBA_PARAMETER_REFERENCE_TESTS`)
      - how loud a click is above the low sines it breaks (`hba/core/test/click.h`: `peakAboveDb`, which an engine's tests hold a moved control to)
      - how much of a sweep a test plays (`hba/core/test/sweep.h`: `sweep`, `sweepStep`, `sweepLimit` and `HBA_SWEEP`, which sample a sweep over one path's settings under RealtimeSanitizer and at the quick depth, `HBA_TEST_DEPTH=quick`, and play it whole everywhere else)
      - what a render costs, other work on the machine left out (`hba/core/test/render_clock.h`: `threadSeconds`, for a render on the test's own thread, and `leastMs`, for one that starts threads)
      - an environment variable as a test reads it (`hba/core/test/environment.h`)
      - a preset as a release before a label was renamed wrote it (`hba/core/test/renamed.h`: `restoreOldLabel`)
      - an engine that holds its laws' last answers (`last_value.h`) playing the bits of one that works each out afresh, one setting moved at a time (`hba/core/test/held_laws.h`: `checkHoldingChangesNothing`, given both engines by the product's player, `held_laws_player.h`, through `hba_held_laws_tests` in `cmake/StudioHelpers.cmake`)
  - `modules/visage-ui` (`hba_visage_ui`):
    - single embedded Inter font bundle (`hba::ui::fonts`)
    - studio dark-chrome colour tokens, `colour::lerpArgb`/`scaleRgb`, `fontPx`, the one place a font is made and always with its display's scale, and the `Live` flag (`theme.h`)
    - the shared Visage window/timer host `StudioEditorWindow` (`editor_window.h`, with the Tab order a product may rank through `orderFocus`, and `setNarrow`, how a window narrower than `kNarrowBelow` with fingers lays its frames out: nothing in it scrolls)
    - a touch screen's fingers on an editor, the rules an iPad plays by and the desktop tests drive (`touch_router.h`: `TouchRouter`, each finger its own control, a control drawn smaller than 44 points answering in a 44-point square, nearest first, one within 22 points pressed, a held finger opening the control's menu, a control hidden under a finger let go of, a double-tap from any fingers, `TakesFingers`, a control that takes several at once, and `smallTargets`, the controls a finger cannot press in a square of a given side; its tests are `modules/visage-ui/tests/FingerTests.cpp`)
      - `KeepsToRow`: a control in a row beside a surface the player drags, pressed above and below only in its own square
      - `KeepsToSquare`: a control beside places a finger taps on the surface they share, pressed only in its own square
      - `HasNoMenu`: a control with nothing to hold for, so a finger that rests on it or drags it slowly keeps its press
      - `HeldPress` (`held_press.h`): a press that sounds while it is held, as Touch Play's does, for which no menu opens
    - the menu every editor opens, through `Context::showMenu` (`menu.h`: `Menu`, Visage's popup menu; for fingers its rows are 44 points tall, a finger picks as it lifts, one that moves scrolls a list longer than the window, and one outside closes it and presses nothing)
      - drawn in the editor's type, near-black and accent, with a tick beside each option an editor selects (`visage::PopupMenu::select`, the value chosen now) and a dot beside a submenu selected for holding it (its tests are `modules/visage-ui/tests/MenuTests.cpp`, which Diptych's UI tests build)
      - its colours, measures and marks are `menu_look.h`'s (`MenuLook`, `MenuMeasures`, `MenuMark`), which the desktop's JUCE menus read too
      - `EditorBase::showMenu` opens one for the plug-in (the preset menu on iOS)
    - how big an editor is shown (`editor_size.h`: the size menu's steps, the scale it opens at, `fittedExtent`, the design shown whole in an area of another shape, `partShown`, whether an area shows the design or a product's narrow layout, and `EditorDesign`, a design size that fails to compile unless the editor opens whole on a 1366×768 screen; `kNarrowBelow` and `narrowScale`, the width under which an iPhone or iPad window shows a product's narrow layout and the scale it draws at)
    - `linearToDb`, the keyboard-focus ring, and `FocusVisibility` (`controls.h`)
    - the host preset menu's grouping (`preset_menu.h`: `forEachPresetGroup`, `copyABMenuLabel`)
    - accessibility descriptors (`accessible_controls.h`: `ParameterControl`, `ActionControl`)
    - the modulation-curve gesture editor (`movement_edit.h`)
    - the Linux X11 file-drag pointer release (`src/x11_file_drag.cpp`)
    - Editors are built from the kit below.
  - `modules/visage-ui` also builds the **studio kit** (`hba_studio_kit`, namespace `hba::kit`, `include/hba/kit/`), which every editor links:
    - a product implements the runtime `kit::Model` (parameters and modulation sources by index, like JUCE's own parameters; wheel and arrow nudges call its virtual `beginNudge(id)`; `model.h`)
      - written once over the product's matrix and parameter tables by `TypedModel<Model, Kit>` (`typed_model.h`: the product's `Kit` names its matrix, help, macros and, where it has them, its Motion, units, source tags, ticks and what plays at rest; its model only what the engine reports and what is its own)
      - shared by every frame through `kit::Context` (scale, the display's scale its text is measured at, clock, the product's light, modulation state, and `touch`, the layout a finger plays, on iOS: `touchPx`, a size at least 44 points, a page's rows a finger apart, `rowAfter`, and the deck taller; `context.h`)
    - gets the controls with one hand:
      - `Tape` (engraved scale, ticks it snaps to, rail, typed values, Alt-drag depth, `setLabel` where a control is named by what it does now), `TokenRow`, `Toggle`, `TabRow`, `TextButton`, `EnvGraph`, `Chooser`, `DragPad` (`controls.h`, `pads.h`)
      - the voicing section every instrument shares (`voicing.h`: voice, portamento, glide drawn, bend, octave, quality, and the macro bar's summary that opens it)
      - the response editor (`mapping.h`: each matrix route's own curve, `hba::dsp::MapCurve`, every destination of one source on one axis)
      - `Graph`, a display that is the control (handles that move one or two parameters, live modulation, GPU-drawn `Trace` curves (`setTint` for a second colour), grid and axes; `graph.h`), beside which values sit as compact tapes (`Tape::setCompact`)
      - the modulation gestures (right-click menu on any control, source strip, carrying a source onto a control, overlay; `mod.h`)
      - the macro bar (`macros.h`)
      - matrix page (with a via column where the product's `Model::routesVia()` says its routes can be scaled by a second source; its tests are `modules/visage-ui/tests/MatrixTests.cpp`, which Diptych's UI tests build), curve editor and shape shelf (`motion.h`), and the matrix page whole (`motion_pages.h`: `makeMatrixPage`, given the product's own tabs)
      - preset library with search, favourites and product-measured fingerprints (`library.h`)
      - top bar (`top_bar.h`, with Mutate and its amount where the product's table marks parameters `ParamInfo::mutate`, which `Model::mutate` varies as one undo step; with fingers it is laid out from the meter leftwards, so nothing in it meets; its tests are `modules/visage-ui/tests/TopBarTests.cpp`, which Diptych's UI tests build)
      - deck pages and their grammar (`page.h`, `deck.h`: `display()` the picture in the centre, `valueAt()` its compact values on the right)
      - hover tooltips (`tip.h`, which keep their own copy of the text a control gives them; its tests are `modules/visage-ui/tests/TipTests.cpp`, which Diptych's UI tests build)
      - the one text field (`field.h`)
      - a one-shot's audition pads and WAV drag-out corner (`play.h`, whose `DragOut` is greyed while the product's `Status` says `empty`; its tests are `modules/visage-ui/tests/DragOutTests.cpp`, which Cutline's UI tests build)
      - a stage's Touch Play: a press that plays only while the product's `touchPlay` is on, HOLD (local or backed by a host `holdParam`), the chord, the PLAY and HOLD chips' grammar, and the press ended by any release, a cancelled one too (`touch.h`: `TouchAudition`, told only how the product plays; `git grep -l TouchAudition -- products` names those that have it)
      - the hit picture — heat map, cached layer, engine-clock playhead (`hit.h`)
      - the sample engines' pictures, Granular, Additive and Spectral, each the control of its engine (`sample_engine.h`: plain data plus parameter ids, the engine's laws passed in; Kindred’s `kd-ui-tests` build `modules/visage-ui/tests/SampleEngineTests.cpp` and Kymogram’s `vn_ui_tests` check the voice pictures against the same laws)
      - a place on a drawn surface that the keyboard and a screen reader can reach (`Hotspot`, `hotspot.h`)
      - what a wheel event moves a control by, a mouse's notch or a trackpad's travel (`WheelSteps`, `wheel.h`, which no control or stage reads by its sign instead; its tests are `modules/visage-ui/tests/WheelTests.cpp`, and `WheelControlTests.cpp`, which Diptych's UI tests build)
      - words side by side as fingers press them, each in a square of 44 points where the row has the width (`FingerRow`, `finger_row.h`; the tokens, tabs and source strip lay themselves out by it with `touch`)
      - MIDI learn on any control (`learn.h`: the menu's Learn and Forget, the control waiting, its CC mark, the editor's notices)
      - `Shell` (window, clock, overlay, off-screen driving, keyboard focus as a window gives it: a click to the control it lands on, Tab along the window's order; `shell.h`)
        - with the shared harness script language (`script.h`, whose `focused` names the control the keys go to and whose `finger` is a finger on a touch screen played by the iPad's rules, `hold` a finger held until its menu opens, `touch on` the touch layout and `touchTargets SIDE` a failure for each control a finger cannot press in that square, on every leaf of a narrow window's page, and for a frame that is on none; `Shell::finger`'s tests are `modules/visage-ui/tests/FingerTests.cpp`, which Diptych's UI tests build)
          - `expect contrast.X.Y.W.H`, what is drawn in a box of the picture: near 0 where nothing is
          - `deck away`, the deck put away as an iPad app does for its playing surface, until a page is opened or `deck shown`, and `expect deck 0`, whether it is in sight
          - `window W H`, the editor in a window of that many points (its narrow layout where it is narrow enough), and `leaf NAME`, that page turned to the leaf whose tab names it
          - `tap NAME` and `pull DX DY NAME`, a finger on the middle of the control so named, wherever the layout has it
        - the check for open or mismatched parameter and matrix gestures (`snapshot_gestures.h`: `SnapshotGestures`)
        - the harness's whole command line (`snapshot_main.h`: `runSnapshotMain`, a product's `<ns>-ui-snapshot` given its note, its own keys and, where it has them, its own shot options, and `--display-scale S`, the display's scale it draws at: 1 unless asked, whatever the machine's screen, so a picture or a test is the same on every machine; 2 draws as a Retina display does, and a test preset asks every `ui.script` test for one through `HBA_DISPLAY_SCALE`)
        - the spectrum an effect's harness shows, of the sound its engine takes or plays (`snapshot_spectrum.h`: `SnapshotSpectrum`)
        - under `EditorBase`, which every product's `Editor` derives from for what a host drives (attach, size, Linux events, a PNG; `editor.h`)
          - `setCornerInset`, how far an iPad window's own controls reach in from its top-left corner, which the top bar leaves clear
    - a product's deck is its context, the stations, Motion, library and where a modulation source opens (`studio_context.h`: `StudioContext<Model, Focus>`, `DeckPlan`, `choiceOf`, `flagOf`, `Key`, the top bar's and the library's shared wiring, and the two ways to a page: `openStation` and `openMotion` for a player who asked for it, which bring back a deck put away, and `setFocus` for a press on the stage the page only keeps up with)
    - its editor the top bar, stage, deck and macro bar placed in the shell (`deck_editor.h`: `DeckEditor`, `DeckLayout`, whose `narrow` opts a product into the narrow layout; Nitride, Diptych, Pole Field and HBA-3X12), whose deck `EditorBase::showDeck` puts away for an area too short for the whole design, the macro bar closing up, until the player opens a page and `onDeckWanted` asks for it back (`heightWithoutDeck`; its tests are `modules/visage-ui/tests/DeckAwayTests.cpp`, which Diptych's UI tests build)
      - the narrow layout (`narrow.h`: `NarrowLayout`), in which nothing slides under a finger: the top bar, the stations' tabs and the page's picture stay, and the page is turned in leaves by its tabs, its groups first, then the macros and the sources. A page says what goes where (`page.h`: `group`, `picture`, `wideOnly`, `narrowOnly`, `drawn`, `setNarrowTabs`, `cover`) and the product's stage places its own parts (`NarrowStage`). Lists of names alone scroll. Its tests are `modules/visage-ui/tests/NarrowTests.cpp`, which Diptych's UI tests build
      - what a stage and a deck in that layout share: the stations' tabs, placed and drawn where their `Hotspot`s stand (`station_tabs.h`: `StationTabs`; Diptych, Pole Field and HBA-3X12), the height of the row of sources (`SourceStrip::narrowHeight`) and Motion's tabs for a product whose design has none (`motion_pages.h`: `addMotionTabs`)
      - how a page's groups are shared out among its leaves (`leaves.h`: `planLeaves`, `shareHeight`, heights alone; its tests are `modules/visage-ui/tests/LeavesTests.cpp`)
    - Colours come from `kit::Theme` (ink, near-black, the product's own accent: `oklchArgb(hue)`); text from the kit's type voices, drawn and measured at the display's scale (`text.h`; its tests are `DisplayScaleTests.cpp` and `FallbackGlyphTests.cpp` in `modules/visage-ui/tests`, which Diptych's UI tests build); motion from frame-rate-independent easing (`anim.h`).
    - Every product but Afterbar, whose editor is JUCE components, is built on it; their scripted sessions run as tests (`products/<product>/tests/ui/scripts`).
  - `modules/plugin-host` (`hba_plugin_host`):
    - what in it needs no JUCE is `hba_host_core`, under `modules/plugin-host/core/include`, which the modules suite tests on its own
    - shared timing, cancellation, stereo output, notes that outlast their keys, release tails and fades for offline WAV exports (`stereo_bounce.h`, in `hba_host_core`)
    - the probes the products' plug-in tests share are `hba_plugin_host_testing`, under `modules/plugin-host/testing/include`, which only tests link:
      - a session an earlier release saved, read from `factory/release/fixtures` (`recall_fixture.h`)
      - one key held on two channels, let go of in either order, and a release of a key nobody holds (`held_keys_probe.h`: `heldKeyFaults`, which every effect with a key runs)
      - a chord held on an instrument's stage through a host's reset and a new prepare (`held_touch_probe.h`: `heldTouchFaults`, which every instrument whose Touch Play plays notes runs)
      - the message thread run until what a test waits for holds (`message_thread.h`)
      - JUCE started for a test that opens its windows on a desktop, which on X11 outlives another test's window closing (`desktop_test.h`: `DesktopTest`)
      - a picture of a component searched for a colour, and kept to look at (`component_shot.h`)
      - a host driving blocks at device speed, back to back with the real-time flag, or offline (`playback_modes.h`)
      - the order an Audio Unit lists a plug-in's parameters in (`audio_unit_order.h`: `audioUnitOrder`)
      - an instrument run as JUCE's player runs its app, and what it plays with nobody touching it (`standalone_probe.h`)
      - one edit of each kind a session keeps beside the parameters, a route, a Motion curve and a macro's name, made through the model as the editor makes them (`model_edits.h`)
    - `testing/clap_probe.cpp` is the CLAP host every product's CLAP plays in: noise, a tail in range, Quality or Oversample read back during state loads while it plays, and the tail states its plug-in target declares through `HBA_CLAP_INFINITE_TAIL` and `HBA_CLAP_FINITE_TAIL`, with `HBA_CLAP_TAIL_STATE_TEST` for a state fixture
    - JUCE host bridge helpers:
      - `StateMailbox<T>` (with `read(fn)`, and `revision()`, which counts its changes) and `TelemetryChannel<T>`
      - `VisageSurface` (on iOS, `cornerInset`: the window controls' reach, from UIKit's corner-adapted safe area), and on iOS `ScreenRegions`, what of the editor the camera, the home indicator and the system's bars cover and where a folding screen is bent
      - `StudioPluginEditor` (`plugin_editor.h`, which also opens the editor at a size that fits the screen and offers the size menu, and on iOS shows the design whole in whatever area the app or the host gives it)
      - `StudioAboutPage` (the studio's masthead above the product's own page; it needs only JUCE, so Afterbar's editor, which has no Visage, shows it too) & `kitAboutConfig` (`about_page.h`)
      - where that size is kept (`editor_scale.h`: the session's `editorScale` property and the product's size for new instances)
      - where the Mutate amount is kept (`mutate_amount.h`: the session's `mutateAmount` property)
      - the test every instrument with a Mutate runs (`mutate_probe.h`: `probeMutate`, and `HBA_MUTATE_TESTS`, which makes it one test case a sound)
      - the test every instrument whose WAV pad renders the sound as it is set now runs (`wheel_export_probe.h`: `probeWheelExport`, the file played with the mod wheel where the player has it)
      - `MidiExpressionParser`
      - `mpe.h` (the session’s MPE switch, which `StudioProcessor` detects when reporting host capability)
      - `test/mpe_probe.h` (`probeMemberIsolation`, the instrument processor test for channel-local pedals and panic)
      - `tuning.h` (`TuningHost`: ODDSound MTS-ESP client, MIDI Tuning Standard SysEx, session-embedded Scala `.scl`/`.kbm`, and `TuningFiles` async pickers; `test/tuning_probe.h`: shared empirical audio-fundamental microtuning test suite; when it tells the product of a change is tested in `modules/plugin-host/tests/TuningHostTests.cpp`, which Diptych's plug-in tests build)
      - `parameters.h` (`makeParameterLayout`, which given only a product's table reads it through the table's own `fromNormalised`, `toNormalised`, `formatValue` and `parseValueText`, and whose ranges snap each value to where a host's 0..1 round trip leaves it (`withRoundTripSnap`), `ParameterReadout`, the engine's read of one parameter's own value, `ParameterSnapshotter`, and `defaultMissingParameters`, which fills absent parameter rows before session restore where the product opts in)
      - `render_midi_block.h`
      - `accessible_controls.h`
      - `CurveStore<N>` (per-lane properties, child-node properties, or a single packed JSON property, `curve_store.h`)
      - `DepthAutomation` (`depth_automation.h`, eight bipolar parameter slots per instance, guarded by the route identity; every `HistorySnapshot` keeps their `Held`, which Undo, Redo and A/B `recall`)
      - `RouteStore<Codec>` (the matrix's routes and the macros' names in the session, with optional `Codec::routesProperty` / `Codec::namesProperty` overrides, `route_store.h`)
      - `OfflineWavWorker` (optionally cancellable renders via `RenderCancel`) / `writeTempMidiFile`
      - `LatestRender` (a thread that renders only the newest request, `latest_render.h`)
      - the on-render Quality kept in the session (`render_quality.h`: `RenderQuality` holds the prepared step where latency depends on it; `render_quality_probe.h` checks stereo bounces and mode switches with and without another prepare)
      - the top bar's CPU figure (`cpu_load.h`: `CpuLoad`)
      - MIDI an instrument's own editor plays, handed to the audio thread without a lock (`played_midi.h`: `PlayedMidi`, in `hba_host_core`; the processor drains it at the start of its block into its MIDI handler and silences its notes when a message was lost; Nitride and HBA-3X12)
      - what an iOS app docks under a product's editor, its playing surface (`editor_dock.h`: `EditorDock`, and `makeEditorDock`, which an app that defines `HBA_EDITOR_DOCK` supplies; the dock's `shareOf` gives itself and the editor each a part of the area the system leaves clear, under or beside each other, and says whether the editor's deck is put away, its `showDeck` gives the deck room when the player opens a page of it, and `StudioPluginEditor` shows the design whole or the narrow layout in its part)
      - a folder made even while another thread or process makes it (`directory.h`: `ensureDirectory`, in place of JUCE's `createDirectory`)
      - `preset_bank.h` (`studioUserDirectory`: ~/Music/Human Being Audio/<Product>/<Leaf>)
      - saving a user preset the one way every product does (`preset_save.h`: `writeUserPreset`, which never overwrites unasked and reports why a write failed, and `PresetSaveFlow`, the name / replace-or-rename / error conversation; `preset_save_dialog.h`: `PresetSaveDialog`, that conversation in the studio's dialogs, owned by each `PluginModel`)
      - the player's preset files (`preset_files.h`, no JUCE: sub-folders as categories, rename, import, export and the trash via `system_trash.h`, none overwriting unasked)
      - the library's actions on them (`preset_library.h`: `PresetLibrary`, which `StudioPluginEditor` wires for every product)
      - a product's presets as one bank: factory, read once a process, and the player's, the session's name, load, step and save (`studio_preset_bank.h`: `StudioPresetBank<Traits>`, the traits naming the product's preset, stores, name property, opening preset (and whether the bank loads it) and the factory's and player's orders)
      - a model's parameters with host gestures and undo, two fingers on one parameter included (`parameter_gestures.h`: `ParameterGestureModel`, which the next one builds on and Livecut Redux's model uses directly)
      - the editor model every product's `PluginModel` derives from: parameters with gestures, Undo, Redo and A/B, presets and the save conversation, favourites and shapes, MIDI learn, the Mutate amount, and the matrix's routes and the Motion curves where the product keeps them (`studio_plugin_model.h`: `StudioPluginModel<Model, Processor, Id>`)
      - the processor every product's `PluginProcessor` derives from: the product's name, an editor, MIDI in, the factory presets as the host's programs, MIDI learn's host, an instrument's bypass (its block played unheard, so nothing let go meanwhile hangs), and the session written and read back as XML (`studio_processor.h`: `StudioProcessor<Processor>`)
      - the update a processor posts from any thread, the audio thread's included, as an atomic the message thread reads 30 times a second (`realtime_updater.h`: `RealtimeAsyncUpdater`, which every processor is in place of `juce::AsyncUpdater`, whose post can block)
      - a released product's Motion lanes from before the matrix read from an older session as Motion and routes (`legacy_lanes.h`: `migrateLegacyLanes`)
      - the factory bank as the host's program list (`host_programs.h`: `HostPrograms`, in `presets/programs.txt`'s order, and `ProgramRoute`, which makes a host's pick one undo step while the editor is open)
      - `UserLibrary` (favourites and saved shapes on disk, `user_library.h`)
      - MIDI learn on a processor (`midi_learn.h`: `MidiLearn`, which moves a learned parameter to its own steps with the parameter's own `setValue` before the block reads its parameters and tells the host on the message thread, one gesture per burst, refuses those the host does not automate and those the product names, and keeps the table in the session, and `MidiLearnHost`, which the shared processor test finds)
      - `StereoAnalyzerBase` and what an effect's editor reads of its audio and engine composed on it (`stereo_analysis_channel.h`: `StereoAnalysisChannel`, the input and output meters, a spectrum of one side, the engine's report and the latency, filled into the product's `Visuals`, and `pushBypassed`, what a bypassed effect shows: the audio passing on both meters and the engine at rest)
      - what a bypassed effect's editor shows, played and then bypassed with quieter audio passing (`bypass_meter_probe.h`: `meterBypassed`, the test every effect with a host bypass runs, and `BypassedTake::faults`, what its meters, gain reduction, report and spectrum show wrongly; `meterBypassedBurst`, for a meter that holds every block's peak until the editor reads it, a bypassed burst then silence before one read), and a block's sample peaks on each side, what a meter shows of audio no engine reported on (`peak_meter.h`: `samplePeaks`)
      - a bypassed effect's input held at its latency and the return from a bypass, that input until the effect's own sound fades in, the effect emptied of what it held from before (`dry_delay.h`: `StereoDryDelay`, in `hba_host_core`; each effect's engine `clearAudio()`)
      - the tail an effect last worked out, kept with every input it came from and found or stored without waiting from any thread (`tail_memo.h`: `TailMemo<Key>`, in `hba_host_core`; Pole Field and Diptych)
      - the host's tempo, position and play state read into an engine's transport, plus the standalone synthetic clock and, for an engine with a `TransportRun`, how long the host's block is (`host_transport.h`: `readHostTransport`, `readClockTransport`, `StandaloneClock`)
      - sidechain bus helpers (`sidechain.h`, `getSidechainPointers(..., inputBus)`)
      - the bus layouts every effect plays and a mono track's input widened onto a stereo output with its sidechain kept (`effect_buses.h`: `isEffectLayoutSupported`, `MonoInputWidener`; `effect_bus_probe.h`: `playMonoToStereo`, the test every effect runs)
      - an audio file the player drops or imports decoded the one way every product does (`audio_file_loader.h`: `loadAudioFile`, its first two channels or their mono fold at the file's own rate, cut at the product's maximum length, a sample that is not a number read as silence, or the reason it did not load; its tests are `modules/plugin-host/tests/AudioFileLoaderTests.cpp`, which Hitglide's plug-in tests build)
      - a JUCE menu drawn as the kit's, in a window of its own with JUCE's keys and scrolling, which the preset and size menus are on a desktop (`juce_menu.h`: `showJuceMenu`; its tests are `modules/plugin-host/tests/JuceMenuTests.cpp`, which Hitglide's plug-in tests build, and `EditorMenuTests.cpp`, which every product's run)
      - the questions and errors an editor asks, in its own look (`studio_dialog.h`: `StudioDialogs`, an owner's dialogs, one open at a time, with `ask` and `tell`, and `StudioDialog`, one of them: a window on a desktop, and on iOS a box in the editor's own view, its targets 44 points and clear of the on-screen keyboard; Return's button is the main one, and no key goes on to the host; a model on `StudioPluginModel` calls its `tell`; its tests are `modules/plugin-host/tests/StudioDialogTests.cpp`, which Hitglide's plug-in tests build, and `EditorDialogTests.cpp`, which every product's run)
      - the editor's type in what JUCE draws beside it, those menus and dialogs (`studio_text.h`: `studioFont`, `drawStudioText`)
      - what an open editor tells code handed only its component, its kit model and its menus' and dialogs' look (`kit_model_host.h`: `KitModelHost`, which `StudioPluginEditor` is)
      - a JUCE menu as the kit's, which the preset menu is on iOS, where JUCE's opens a submenu only for a held finger (`kit_menu.h`: `kitMenu`; its tests are `modules/plugin-host/tests/KitMenuTests.cpp`, which Hitglide's plug-in tests build)
      - the audio files a drop or a file chooser takes, every extension that loader decodes on all three systems (`audio_files.h`, in `hba_host_core`: `kAudioFileExtensions`, `isAudioFile`, `audioFileWildcards`, and `audioFileTypes`, the names a hint or tooltip gives them, which a repo rule makes the only list a product's text spells out; the loader's tests fail when the list and JUCE's formats part)
      - OS file drag-out (`external_file_drag.h`, which gives the host its own copy of a temporary WAV in the product's `Bounces` folder: `keepForHost`, `offline_export.h`)
- `products/`:
  - `tract-form` — Polyphonic formant synthesizer with eight voiced and eight noise operators, sidechain capture and a 16-step sequencer (JUCE 9 + Visage 1.0)
  - `pole-field` — 14-pole Z-plane morphing filterbank (JUCE 9 + Visage 1.0)
  - `cutline` — Eight-lane drum machine & sequencer whose grid is what plays: five drum engines per lane through a kit bus, PLAY performance pad & MIDI slicer (JUCE 9 + Visage 1.0)
  - `torus-glide` — Bar-locked Shepard-Risset & polyphonic chord-bend pitch-manifold synth with five independent MPE paths (JUCE 9 + Visage 1.0)
  - `strike-body` — Phase-locked neuro snare, clap, rim, tom & nonlinear modal percussion synthesizer; kicks are Kick Stencil's (JUCE 9 + Visage 1.0)
  - `livecut-redux` — Breakbeat & spectral live slicer (JUCE 9 + Visage 1.0)
  - `kick-stencil` — Kick synthesizer with transient import and sidechain alignment (JUCE 9 + Visage 1.0)
  - `subprint` — Reese synthesizer with stereo print generation and stacking (JUCE 9 + Visage 1.0)
  - `prism-vein` — Chord resonator & spectral colour FX: Lattice, Comb, Vocoder & Freeze engines over a mono sub, with Bark auto-tame and per-string MPE (JUCE 9 + Visage 1.0)
  - `hba-2x9` — Dual-filter saw-stack & wavetable polyphonic synthesizer with inter-filter ADAA2 saturation (JUCE 9 + Visage 1.0)
  - `resolvent` — Phase-locked partial mover: every partial glides into the harmony you choose, with per-finger MPE targets and echoes that resolve into it (JUCE 9 + Visage 1.0)
  - `backplane` — Phase-coherent 3-way STN & multiband modular FX workstation with drawable Poly-ADAA2 LUTs (JUCE 9 + Visage 1.0)
  - `phase-weld` — Cross-track acoustic force-field stereo FX with 24-band Bark carving, stereo-azimuth spectral parting, 0° kick-sub phase lock & lock-free Peer Field Bus
  - `diptych` — Dual filter: any two of the shared filter models in series, parallel, left/right or mid/side, with the modulation matrix (JUCE 9 + Visage 1.0)
  - `drive-braid` — Three-band distortion with independent pair and three-way interactions, in development (JUCE 9 + Visage 1.0)
  - `skewline` — Giant-FFT group delay and phase scaling with a protected bass range, in development (JUCE 9 + Visage 1.0)
  - `lumenverb` — Reverb: a Dark Velvet Noise chamber (decay through gate to reverse swell) crossfaded with an eight-line Kronecker FDN with shimmer and freeze (JUCE 9 + Visage 1.0)
  - `sendust` — Tape echo: a Jiles–Atherton hysteresis WDF tape head over a four-head delay with wow, flutter and Kronecker dub feedback, or as a tape bus (JUCE 9 + Visage 1.0)
  - `peak-mantle` — Loudness chain: dispersive allpass chirp, 3-band OTT, 24-band Bark masking clipper and 4x oversampled limiter, in Precision or zero-latency Direct mode (JUCE 9 + Visage 1.0)
  - `hitglide` — Closed-loop ballistic rhythm-to-pitch continuum instrument and break-to-tone FX (JUCE 9 + Visage 1.0)
  - `hba-g96` — 2D Voronoi timbre-terrain granular and extrema-locked polyphonic synthesizer (JUCE 9 + Visage 1.0)
  - `nitride` — Polyphonic wavetable, thru-zero linear FM, and dual nonlinear-filter synthesizer (JUCE 9 + Visage 1.0)
  - `hba-3x12` — Twelve-voice additive synthesizer with three bar-synchronised harmonic clocks (JUCE 9 + Visage 1.0)
  - `isotidal` — Twelve-voice spectral synthesizer with 512 bandwidth-enhanced partials, viscous advection and WAV or PNG resynthesis (JUCE 9 + Visage 1.0)
  - `orbit-tension` — 4-node cross-feedback modulation, nonlinear resonance & live audio-morphing space FX with Orbital Morph Arena, Passive Energy Tank & LR4 Sub Shield (JUCE 9 + Visage 1.0)
  - `kymogram` — Twelve-voice sampler synthesizer: Classic, Granular, Additive and Spectral, loop-window, Wavescan and slice playback of 24 sources or the player's own sample through a clocked, quantised vintage converter and a morphing z-plane filter (JUCE 9 + Visage 1.0)
  - `vitrelith` — 12-voice polyphonic physical-modeling, VPM & formant-exciter synthesizer with Dispersive Waveguides, 16-mode Coupled Chladni Modal Body, 3-band Formant Skirt & 4-lane Free EG (JUCE 9 + Visage 1.0)
  - `varactor` — 12-voice West Coast complex-oscillator, ADAA2 wavefolder, nonlinear CdS vactrol low-pass gate, diode-acid filter & 32-step polymetric parameter-lock sequencer / arpeggiator synthesizer (JUCE 9 + Visage 1.0)
  - `hatflux` — 8-voice MPE physical & analog hi-hat, cymbal, granular shaker & 4-lane polymetric micro-groove top-loop synthesizer (JUCE 9 + Visage 1.0)
  - `kindred` — Nine-pad MPE sample instrument on a 48 kHz timbre map of the player's own sounds, with four pad engines, a step pattern and factory kits as recipes drawn from the map (JUCE 9 + Visage 1.0)
  - `stage` — Visuals played by a track, in development: notes choose scenes, and the sound, MIDI and Motion play eight controls each scene names. Its companion Stage Sound (`sound/`) sends the mix, and the Stage Screen (`app/`, Electron) draws the scenes and has Claude write them (JUCE 9 + Visage 1.0)
  - `afterbar` — Experimental audio-to-MIDI transcription and composition tool (JUCE 9)
- `factory/`:
  - `factory/release/live_layouts.py` builds the optional Live VST3 defaults and Racks from the parameter references. See [Host Automation](docs/Host-Automation.md).
  - Python release packaging (`factory/release/`: VST3, AU, CLAP and the app; the pinned `pluginval.sh` and `clap-validator.sh` that CI and releases run; `linux-install.sh`, the `install.sh` of the Ubuntu archives, which installs for the user and uninstalls only what it installed; `payloads.py`, which keeps the plug-ins an All Plugins bundle built for the next one)
  - verification (`verify_product.py`, `verify_recall.py`)
  - CI/quality tooling (`factory/quality/`)
  - the merge queue's status and alarm (`factory/release/queue_status.py`, which `.github/workflows/queue-watch.yml` runs after every Studio checks run, every push to main and on a timer, and which also starts main's two-hourly build, the bundle's nightly check and Store watch)
  - offline audio demo renderer (`factory/showcase/`)
  - the parameter references' regenerator (`factory/manuals/parameters.py`)
  - what every product's `tools/assign_macros.py` shares (`factory/macros_lib.py`: the `--check`/`--rewrite` command line, reading and writing the presets byte for byte, the rules every preset's eight macros keep, and the route builders; the script keeps its own macro table or design code, destinations and slot count)
- `research/`: offline studies (the gain study drives the Livecut Redux and Tract Form engines; CI compiles it in the factory job), the redesign study of Ligature, a retired product, and `research/performance/`, the VST3 playback benchmark (`run.py`, `report.py`).
- `film/`: the studio's videos in Remotion, and the takes, footage, narration and mixes they are made from (`film/README.md`).
- `design/`: the studio mark and installer artwork (`design/studio/render-installers.sh`).
- `docs/`: CI timing and audit trackers (`ci-audit-2026-11-30.md`, `native-pr-timing.md`), and `docs/architecture.html`, the measured map of the modules, what each product shares and what it still writes for itself (open it in a browser; its numbers live in one `ARCHITECTURE` object). It was measured on 2026-12-12 over 26 products: Afterbar, Varactor, Hatflux and Kindred came later, and its counts are of that day.
  - `docs/state-machines.md`: what in the plug-ins, the shared modules, Stage, the website and the release tooling moves between states, what must always hold, the bad states the code could reach and the tests that hold each fix. A change to a machine in it changes its table in the same pull request.
  - `docs/DEVELOPMENT.md`: machine setup, builds, checks, the website and what a pull request goes through. `README.md` is the front page for musicians, so build and test notes go here.
  - [Studio principles](#which-principles-to-read) and the [listening test](docs/PRODUCT.md#hear-the-difference-at-the-source) with its settings and comparison passages.
- `.claude/skills/`: the studio's agent skills (`hba-plugin-editor`, `hba-preset-macros`, `hba-product-media`, `hba-shared-platform` for building on or consolidating into `modules/`, `hba-landing-prs` for taking a PR through the merge queue, `hba-side-machines` for building and testing on the founder's Windows and Ubuntu machines before CI, `hba-touch-editor` for how an editor answers fingers on an iPad).
- `web/`: Next.js + React website (`https://humanbeingaudio.com`): plain TypeScript in `lib/`, the server's Effect programs, config and vendor services in `server/`, pages and routes in `app/` (`web/AGENTS.md`). `npm test` there reads `studio.json`, `products/*/presets`, `products/*/docs/parameters.json` (each plug-in's manual at `/plugins/<slug>/manual`), C++ lines quoted by the Pole Field guide, and `factory/release`, so product changes can break it.

## A product's stage
A product's optional `stage` in `studio.json` decides what builds, releases, sells and shows it:

| Stage | CI | Release | Store | Website |
|---|---|---|---|---|
| `development` | built and tested | refused | no | nothing |
| `experiment` (always `tier: free`) | built and tested | free, on GitHub | no | an unlisted `/lab` page |
| none: released | built and tested | yes | when `tier: paid` | its page, manual and changelog |
| in `archive`: retired | its code is gone | no; its final release is given away | archived by hand | `/archive` |

Until 2027 `web/lib/listing.ts`'s `PAID_PRODUCTS_LISTED` is `false`: the website lists and sells no `tier: paid` product, though each is still built, tested and released, and a pull request that sets it to `true` brings them back. A retired product's slug, name, bundle ID and plug-in codes, its companions' included, are never used again. The four runbooks (add in development, open an experiment, release, retire) are in `factory/release/README.md`, "A product's stage".

## Real-Time Audio Safety & Compiler Rules
- Every engine `process()` path MUST be zero-allocation, lock-free, syscall-free, and pass Clang `-Wfunction-effects -Werror=function-effects` (`[[clang::nonblocking]]`) plus RealtimeSanitizer (`cmake --workflow --preset rtsan`, Linux only).
- RealtimeSanitizer runs every engine test. A slow one samples its sweeps there with `hba/core/test/sweep.h`; none is compiled out under `HBA_RTSAN`, and `hba_realtime_suite` leaves out only the tests that read a clock (`"~[timing]"`) and Livecut Redux's two tags that play no engine. It watches every marked function, not only an engine's entry points: tests call hundreds of them directly. To make it cheaper, change `cmake/realtime`, never what is marked.
- Every product's `hba_program_tests` (`modules/plugin-host/tests/RenderTests.cpp`):
  - plays every program at 44.1, 96 and 192 kHz in blocks of 0, 1, 7 and 333 samples, through its bypass too, with a rolling transport and a SysEx longer than a plug-in reserves. On Linux each block plays from a nonblocking function under RealtimeSanitizer (`hba_realtime_probe`, `cmake/StudioHelpers.cmake`), so `processBlock`, `processBlockBypassed` and every shared piece under them are checked as the plug-in ships.
  - holds a key and the pedal through a bypass, through a host's reset and through a new prepare: none may leave a note sounding, a pedal down or a wheel moved, and an instrument is silent while bypassed, its sidechain fed.
- Only pull requests can request `HBA_TEST_DEPTH=quick`. The queue runs at full depth, with the same RealtimeSanitizer sampling described above, and so does main's build when it tests (it only refreshes its caches once the queue has passed its range). `HBA_TEST_DEPTH=quick ctest --preset engine` runs the quick depth locally.
- Processor owns Undo/Redo & A/B `hba::core::History` so history persists across closing/reopening the editor.

## Rules are tests
- The repo's rules are the tests in `factory/quality/test_repo_rules.py`; run `python3 -m unittest discover -s factory/quality`.
- When an agent is corrected, the fix is a check (a rule there, a `static_assert` or a product test) whose failure message says what to do. Guides and skills hold only what can't be checked.
- Comments say why, only where the code can't. No narration, no history.
- Plans, specs and audits go on the HBA ticket and in the PR description; a working copy can sit in the session's scratch folder.

For a prevention pass, use the skill matching the task under `.claude/skills/`:

- [hba-prevent-regressions](.claude/skills/hba-prevent-regressions/SKILL.md) traces fixes and review threads to a constraint and proves it on the old code.
- [hba-no-comments](.claude/skills/hba-no-comments/SKILL.md) turns comment promises into checks and keeps essential rationale.
- [hba-formal-verification](.claude/skills/hba-formal-verification/SKILL.md) replays ordering failures against a bounded model and the implementation.
- [hba-test-contracts](.claude/skills/hba-test-contracts/SKILL.md) checks what a replacement test protects before an old assertion goes.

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

# The same on a computer other agents are building on, in turn with them (a slot for every five cores):
python3 ../../factory/quality/build_slot.py -- sh -c 'cmake --build --preset dev && ctest --preset dev'

# The editor's scripted sessions in a Debug build, the only one with Visage's assertions on, at a display's scale of 1 and 2:
CPM_SOURCE_CACHE="$HOME/.cache/CPM" cmake --workflow --preset assertions

# Engine-only fast loop (no JUCE/Visage):
cmake --preset engine -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset engine
ctest --preset engine

# Format ONLY changed C++ lines (same paths as CI, which uses clang-format-22 — never full-file format untouched files):
git-clang-format --binary clang-format origin/main -- products modules research factory/showcase \
  ':(exclude,glob)**/third_party/**' ':(exclude,glob)**/libs/**'

# Standalone shared modules unit tests (hba_dsp, hba_core, hba_host_core, the curve gestures of movement_edit.h):
cmake -S modules -B modules/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build modules/build
ctest --test-dir modules/build --output-on-failure

# Generate root compile_commands.json for clangd from whichever dev builds are configured:
python3 factory/quality/native.py editor --available
# Index only a configured engine build for DSP work:
python3 factory/quality/native.py editor --preset engine diptych

# Factory & quality tests (`python3 factory/quality/run_tests.py <folder>` runs either in several processes, as CI does):
python3 -m unittest discover -s factory/quality
python3 -m unittest discover -s factory/release
```
