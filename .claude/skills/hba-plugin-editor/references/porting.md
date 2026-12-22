# Bringing a product onto the kit

How Tract Form went from its own editor to the studio kit and the design system (`design-system.md`), in the
order that worked, with the traps it hit. HBA-2X9 was the first product on the kit; Tract Form proved the kit
general; every other product has since followed this path, so use it for a new one. Read the root
`AGENTS.md` (and the product's own, where one exists — Tract Form has one), the product's `README.md`, and its
tier, as the founder set them on 2026-11-30:

| Tier | Products | Editor work |
|---|---|---|
| Flagship | HBA-2X9, Tract Form, Strike Body, Cutline | full design time, one at a time, in Live |
| Catalogue | Torus Glide, Pole Field, Kick Stencil, Prism Vein, Livecut Redux | the frame and a restyle pass |
| Lab | Subprint | the port, and no design time |

Every product begun after the tiers were set was built on the kit from its first commit and has nothing to port.

**Hue**: each product has one, an OKLCH hue (`kit::oklchArgb(h)` in the product's `ui/src/theme.h`, from
`web/lib/catalog.ts` until it moves into `studio.json`). The kit's alert red sits at hue 28°: a product hue within
about 20° of it makes a real over and the product's selection look alike (Strike Body moved from 24° to 350°) —
raise any collision with the founder rather than restyling the alert.

**Paired products** (Strike Body with Kick Stencil): design them together. Same parameter conventions, the same value
parser in `modules/core`, the same words (voice modes, key modes, quality labels, export), shared pictures built
once in the kit (a hit view of layers and their alignment, a shaper's transfer, a disperser), the same renderer
flags. Clear word collisions before building: Kick Stencil's "Kit Matrix" is not the modulation Matrix; Strike Body's
four built-in "macros" become ordinary performance parameters that preset macros route to.

## 1. Engine and core first (so the editor has something true to draw)

- **Host parameters**: the eight macros are parameters 0–7. Ableton Live shows an empty device panel when a
  plug-in has more than 64 automatable parameters, so keep at most 64 automatable: mark setup choices
  (oversampling, bend range, octave, LFO destinations…) non-automatable. Whole banks of eight for Push.
  `static_assert` both in core.
- **Parameter conventions the kit reads** (get them right in the product's table, not in the product's model):
  - `ParamInfo::skew`: real = min + span·norm^skew, and 0 means logarithmic (`hba::core::param_math`). JUCE's
    `NormalisableRange` skew is the inverse (norm = lin^skew): never copy a JUCE skew factor directly into
    `ParamInfo::skew` or every tape will be mis-scaled.
  - `"%"` is a 0..1 value shown ×100 (as are unit-less −1..1 balances). A product storing 0..100 converts.
  - Log for frequencies and times that span decades (skew 0); linear in semitones for tuning; degrees for
    phase, wrapping.
- **Modulation** (the shape both products now share): sources with a polarity table the engine and editor both
  read; destinations derived from the parameter table (every continuous parameter, with its reach and scale);
  routes `{source, dest, amount, map}` where `map` is an `hba::dsp::MapCurve` applied before the amount
  (`mapSource` at control rate, a `MapTable` per slot where routes are read every sample); a matrix of at least
  16 slots; modulators with drawn curves (`hba::dsp::Curve`). An empty map must be bit-identical to no map —
  test it with exact equality over every source.
- **Presets and session**: `macroNames`, `modMatrix` (with optional `"map"`), macro values `macro1..8`; the
  macros' table lives in `tools/assign_macros.py` (see the hba-preset-macros skill). Session state carries the
  same, and the undo/A-B snapshot holds whole routes (maps included) so a map edit is an undo step.
- **What the engine publishes for the editor** (a trivially copyable snapshot through `TelemetryChannel`, read
  once per frame in `refreshVisuals`): each parameter as played (routes applied — the product model's
  `reportedPlayed(id)`, which `TypedModel` turns into the kit's `played`), each source's level
  (`reportedSource`), each Motion lane's report (`reportedLane`), each route's level, the gate (`sounding()`),
  each drawn curve's phase, and the meter's peaks and gain reduction.
- **When a destination is read** decides what modulating it means, so mark it in the destination table:
  per sample (pitch, filters), per block (shared effects, following the newest voice), or **at the hit** (a
  drum's modal shell, strike position, start phase: computed at note-on). A route to an at-the-hit destination
  is sampled when the hit starts; its live dot shows the value the last hit took, and its picture redraws per
  hit.
- **Modulators fit the instrument.** Sustained instruments: LFOs and drawn curves, envelopes. Drums: one-shot
  drawn envelopes per hit, velocity, note, random per hit, macros — an LFO only where it plays a role (rolls).
  Use the shared Motion engine in `modules/core/include/hba/core/motion.h` and `hba::dsp::laneConfigs`, a lane's
  parameter rows from `hba::core::laneRows`, and the matrix as `hba::core::ModMatrix` over the parameter and
  source tables, rather than copying per-product modulator glue.
- **An offline renderer** (`tools/<p>-render --preset P --out W [--phrase …]`) that reads presets (including
  macro values) and renders a fixed length: the preset audit, library fingerprints and engine tests all use
  it. Library prints of a one-shot read its start (`kit::measurePrint(…, PrintFrom::start)`): the last 4096
  samples are its tail.
- **Facts the editor will draw go in core** (one table, two readers): Tract Form keeps its shaper in
  `core/include/tf/shaper_law.h` so the Shaper page draws the curve the engine runs. When you draw a filter, a
  crossover or a shaper, read the engine first — Tract Form's earlier engine high-passed its side *twice* at the
  crossover, gave the growl two more high-passes after its clipper, and its sub's Fit led rather than lagged. A review
  caught all three where the first drawing assumed.

Engine work like this parallelises well: a background agent per product, building the `engine` preset in its
own folder (never the dev build the editor work uses), with tests for bit-identity, the new behaviour, presets
and session round trips. Verify what it reports yourself (rerun the suites, render presets before and after and
compare bytes).

## 2. The editor skeleton (Diptych's files)

The editor's frame, model and context are shared bases; a product writes only its own pictures and pages. Each
base's header opens with what a product supplies, and `products/diptych/ui/` is the plainest whole example. The
layers below the editor (processor, plug-in model, presets, matrix) are in the `hba-shared-platform` skill.

| File | Holds |
|---|---|
| `ui/include/<p>/ui/model.h` | the product's model, deriving from `hba::kit::TypedModel<Model, Kit>` (`hba/kit/typed_model.h`). `Kit` names the product's matrix, help and macro count, and, where it has them, its Motion, units, source tags, scales with ticks of their own and what plays at rest. The model adds only what the engine reported (`reportedSource`, `reportedPlayed`, `reportedLane`, `sourcesAtRest`) and its drawn curves |
| `ui/src/kit_model.cpp` | what the kit reads beyond the tables: `Kit::engrave`, the matrix's groups, `Kit::rest` and the engine's telemetry |
| `ui/src/theme.h` | `kHue`, the `Focus` enum (the stations, then `motion`, then `library`) and `Context : hba::kit::StudioContext<Model, Focus>`, which says where each source opens (`sourcePage`, `sourceStation`) |
| `ui/src/panels.h` | a `Panel` that sees the product's context, the product's `voicing()` |
| `ui/src/stage.cpp` | the signature picture (and its control), the source strip, the stations with live mini pictures |
| `ui/src/deck.cpp` | the pages (`hba::kit::PageOf<Context>`), the responses page, the deck that shows one |
| `ui/src/graph_curves.{h,cpp}` (Diptych: `pictures.{h,cpp}`) | the pictures' formulas that are drawing-only (sampled curves, harmonic positions); anything the engine also computes lives in core |
| `ui/src/pages.cpp` | the macro bar's line (held note + `voicingSummary`), the library's print colours, the top bar config |
| `ui/src/editor.cpp` | `Editor::Impl : hba::kit::DeckEditor<Context>` over a `DeckLayout`; its constructor `open()`s the stage, the deck and the macro bar. `DeckEditor` places the top bar, stage, deck and macro bar; `StudioContext` wires the modulation hooks and where a source opens; the product builds its library and top bar from `context.library()` and `context.topBar()` (`pages.cpp`) |
| `ui/tools/fake_model.{h,cpp}`, `ui/tools/snapshot.cpp` | the off-screen harness, never compiled into the plugin (the snapshot tool's own sources, or a `<p>_ui_harness` library when UI tests share the fake): canned visuals computed once per frame (better: the real engine embedded, so pictures show what it plays), modulators running while silent as the engine's do, open gestures (and open matrix edits) counted. `snapshot.cpp` hands the editor and the model to `hba::kit::runSnapshotMain`, which gives shot and `--script` modes |

## 3. Pages

Follow the page grammar: choices on the left, the picture in the centre as the control, values compact on the
right. For each station:

- **The picture**: `p.display()` — a `graph.h` `Graph` drawing what the module does from the core's formulas —
  a transfer, a response over frequency or harmonics, a waveform, a stereo field — as played
  (`model.played`) with the resting curve as a ghost when modulation moves it, and the output spectrum as a
  shade behind where it helps. It must be the DSP, measured (`precision.md`): the engine's topology and
  rates, its clamps, bilinear filters read at `response::bilinearRatio`, and a truth test.
- **Handles**: one or two parameters each. Follow the pointer (`xUnit`/`xValue` from an `Axis`) for positions
  that mean something on the axis (a cutoff, a time, a split); move relatively (`follow = false`) for values
  the position only stands for (drive, Q); `place`/`pick` for a point on a line or a curve (a vowel chart's
  morph, the first formant's peak). Insets of at least 10 px so a handle at either end is whole.
- **Handles**: `hba::kit::handle(model, name, x, y)`, `handleX`, `handleY` — their dots follow the routes.
- **Values**: `p.valueAt(id, label, column, row)` — a compact tape for every parameter a handle moves, so each is
  typed, stepped, right-clicked and dropped on. A value reachable only through a handle is a bug (keyboard and
  accessibility). Two columns of four: eight values a page. More than eight: split the page with tabs
  (`setTabs`) or put a row of compact values under the picture (`p.value(id, label, x, y)`); never squeeze the
  pitch.
- **Redraw**: a picture that draws parameters it has no handle for must still follow them — `display()` sets
  `animate = sounding`; also `watch` the choices it draws. Tract Form's formant curve froze under modulation
  until this was fixed. A picture **measured** from a render (a drum hit's waveform, a captured scope) is
  re-rendered as set whenever a parameter changes (throttled, off the audio thread), not only on the next hit.
- **Envelopes**: `envelopeZone` is an ADSR. A one-shot's decay or a pitch drop is a `Graph` with handles
  (time across, level or pitch up) or a drawn curve (kit `motion.h`).
- **Modulator pages**: the product's choices on the left, then `addMotionValues` and `addMotion` last (`motion.md`);
  `TypedModel` answers `curveTime`/`curveClock`/`curveSend`/`curveDepth`/`stock*`/`setCurveQuarters` from the
  product's `reportedLane` and the Kit's Motion, and `StudioPluginModel` gives `shapeLibrary` from
  `hba::host::UserLibrary`.
- **Standard sections**: the voicing (`voicingColumn` + `glideGraph`, and `DeckPlan::voicing` naming the station that holds it);
  the matrix page with a Responses button; the Responses page (`makeResponsesPage`) as the motion tab after the
  matrix; envelopes with `envelopeZone` (pass `left`/`width` to put one in the centre).

## 4. Tests

- Truth tests for every picture (`precision.md`): the engine's own filter, shaper or crossover measured with
  `hba::dsp::probe` against what the picture draws, across the parameter range, tolerance stated.
- Scripted sessions in `tests/ui/scripts/` for every interactive picture and page, with `expect` on the values
  they should leave (parameters and `route.N.*`). Update them when a layout moves; a script that only `print`s
  proves nothing.
- Plugin tests through the kit's flows (gesture balance, one undo step per action, route maps round-tripping
  through session state, undo and redo).
- The freeze check (hold a note, shoot twice, the curves must differ) and the idle check (`time N` silent).
- pluginval at strictness 10 and auval; install and ask the founder to restart Live.

## 4b. A generator on the kit

Retired Ligature was built this way; its code is at the `ligature/v2.2.2` tag. A MIDI generator writes its notes on the message thread, so its kit parameters split in two, in one core table
(`lg/params.h`): values that change **what is written** (style, density, energy) regenerate the song and are not
modulation destinations; values that change **how it is played** (velocity, length, octave, strum, swing, the Motion
modulators) are applied by the engine to each note at its onset and are the destinations. One core function
(`lg::playNote`) turns a written note into the sent note; the engine sends with it and the editor draws with it, and two
truth tests hold the pair (the engine's MIDI against `playNote` to a sample; the editor's score against the engine's
MIDI). Host parameters are the macros and the performance settings; every other value lives in the song, so its edits
are the document's undo steps (`kit::Model::begin/set/end` map to one document gesture each). Choices that are not
parameters (a section's key, a bridge's length) use `kit::ChoiceRow` through `Page::choices`; a product's own picture
that is not a `Graph` explains itself with `kit::drawDescription`.

## 5. Traps this session hit

- The shared curve gesture's `press()` returns true only when it changed the curve; grabbing a point returns
  false. Start a drag when the gesture is `active()`, not only when `press()` says it changed something.
- A redraw key recomputed in `draw` as a sentinel repaints every frame; compute it in one function used by
  both `tick` and `draw`.
- A frame on a hidden page still ticks: check `isDrawing()` (it follows the parent chain), not `isVisible()`.
- The macro bar's right-hand line has about 236 px: keep the voicing summary short (the kit trims words from
  the front if it isn't).
- The kit is shared: after a kit change, run every kit product's ctest (`ctest --preset dev` in each; the
  `ui.*` cases are their scripts) and look at a shot of each page that changed.
- A product's engine and presets have other readers: `factory/showcase/clips_<product>.cpp` (CI builds it
  against the `SHOWCASE_PRODUCTS` engines) and the website's `npm test` in `web/` (preset counts, quoted code).
- Root-owned copies in `/Library/Audio/Plug-Ins` shadow a user install of the same plug-in; `auval -a` shows
  which one is registered (see `verify.md`).
- `hba::host::makeParameterLayout` hands each format and parse lambda its own *copy* of the spec: find the parameter
  by its key, never by the spec's address in your table; a test that types a value through `getValueForText`
  catches it.
- An Audio Unit MIDI FX (`aumi`) with an audio input bus it cannot be given fails auval's channel check: leave the
  sidechain off the AU (`juce::PluginHostType::getPluginLoadedAs()` in the buses).
- Geometry a picture works out while drawing (a keyboard's range, a pin's rectangle) must also be worked out when
  the pointer arrives: a press can come before the first draw since the data changed. The harness finds these at
  once, because `focus` + `tick` lays a page out without drawing it (Cutline's kit keys read a stale range).
- In a harness script, give the deck a few frames after `focus` (`tick 15`) before pointing at the new page: the
  page switch happens on the deck's tick.
- A sequencer's "sounding" is its transport running: `kit::Model::sounding()` drives the live dots and the pictures'
  animation, so return the engine's playing flag, and let the stopped pictures resolve with the routes applied as the
  engine reads them (Cutline's `Model::paramsAt`).
- Anything that moves time (Swing, Shift, a nudge) and is read per block can move a hit across a block boundary, where
  it plays twice or not at all: latch it per bar (Cutline's Swing) or follow the window clock (its Shift), and test it
  with the value swept every block.
