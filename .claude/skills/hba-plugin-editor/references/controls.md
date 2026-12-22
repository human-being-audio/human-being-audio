# The control contract

What each table-stakes behaviour means in practice, the edge cases that bit, and where it lives. Most of it is
the **studio kit** (`modules/visage-ui/include/hba/kit/`, sources in `src/kit/`): a product's model
(`hba::kit::Model`, written for it by `TypedModel` over the product's tables) gets these controls and gestures. Product
paths below use HBA-2X9 (`products/hba-2x9/`), which implements `kit::Model` by hand for its own modulation system;
every product but Afterbar now runs on the kit.

## Modulation, end to end

**One source of truth.** A table in the core says, for each matrix destination: which control it moves, how
far a full-depth route moves it (octaves for log-scaled parameters, units otherwise), and whether it is per-voice
or shared. The engine scales routes by it; the editor draws reach from it. `core/include/vl/params.h`
(`modDestInfo`, `modDestFor`); the kit reads it through `kit::Model::reach(param)` (HBA-2X9: `ui/src/kit_model.cpp`).

**Destinations.** Every continuous parameter is one — oscillators, filters, envelope times and sustain (applied a
sample late through a per-voice "held" struct, cleared on note-on), LFO rate/depth, effects, glide, per-voice level.
Shared destinations (LFOs, effects, crossovers) follow the newest voice; keep the last velocity/key when all
voices end so an effect's tail is not cut. Tempo-synced LFOs ignore rate routes (moving the rate would jump the
phase). Append new destinations after the old ones so saved matrices keep their meaning; group them in menus.

**On every control** (kit `controls.cpp` `Tape`, kit `macros.cpp`, the bench plates):
- Right-click → `showControlMenu`: the routes moving it (each a submenu of depth presets, invert, remove),
  "Modulate with" listing every source, reset to default, show the matrix. Re-check that a slot still holds the
  route before acting on a menu pick — a preset or undo may have replaced the matrix while the menu was open.
- Source tags after the label (lit when that source is hovered), and each route's reach drawn on an absolute
  "rail" under the read-out. Bipolar sources (LFOs, key, slide) reach both ways; draw them both ways.
- Drop target for a carried source (register in `Context::modTargets`; outline targets while carrying; the
  one under the pointer in the accent).
- Alt-drag: depth of the picked source; creates the route at 0 if needed; dropped back to 0 it leaves no route
  and no empty undo step.

**Sources** (kit `mod.cpp` `SourceStrip`): a row of chips. Hover lights the controls it moves; click opens its
page; drag (past 5 px) carries it — `carryStart/carryMove/carryDrop/carryCancel` are shared with the macros. A
cancelled mouse-up (focus lost) must cancel, not drop.

**Macros** (kit `macros.cpp`; the product supplies the status line): host parameters 0–7, the first bank of
eight Push and Live show. Each is a matrix source. The number disc is the drag handle
(click it to pick the macro for Alt-drag); dragging the rest of the cell sets the value; right-click lists its
targets with depth/invert/remove, rename, set to zero. The name is the user's or the preset's; otherwise it names
itself after its first target ("CUTOFF 1 +2"). Names travel with presets, sessions and undo.

**Factory presets get macros**, eight written for each preset's own sound (a loose convention: macro 1 the main
tone move, macro 8 width or space). All start at 0 so each preset sounds as designed; routes add to what the
preset already does. The table lives in the product's `tools/assign_macros.py` (`--rewrite`, `--check`), a test
checks every factory preset has named, routed macros, and the `hba-preset-macros` skill's audit measures each
one is audible and level-safe.

**Matrix page** (kit `motion.cpp` `MatrixEditor`; pages of sixteen when a product has more slots): 16 slots in two columns; click source/destination for a
menu (destinations grouped by section), shift/right-click steps back; drag the bar for depth, double-click to
clear; a live dot shows each route's current contribution while sounding.

## Values: typing, snapping, stepping

- **Type** (`Tape::typeValue`, kit `field.cpp` `EditField`): click (not drag) the number, or Return when
  focused. One shared field lent through `Context::editText`, styled with a Visage palette in the editor's ink.
  Commit on Enter or click-away **only if the text changed** (else every click rounds the value), cancel on Escape.
  While the press might still be a click, apply no value — a 1–2 px jitter must not snap the value.
- **Parse** (`core/src/params.cpp` `parseValueText`): read exactly what `formatValue` writes — round-trip test it
  for every unit and special form (HBA-2X9's "O1:65%", "50/50", "F1 70", "Center"). Bare numbers on time scales
  above the range in seconds are milliseconds. Pass the same parser to JUCE so a host's typed entry works. Use the
  shared unit formatting/parsing helpers in `modules/core/include/hba/core/value_text.h` and keep only product
  special forms local.
- **Snap** (`Tape::snapPoints/snap`): every drawn tick is a snap point and every snap point is drawn. Linear
  scales snap to minor ticks on round numbers (20 → 5s, 10 → 2s); log scales to a per-decade ladder
  (1, 1.2, 1.5, 2, 2.5, 3, 4, 5, 6, 8); named grids (`setGrid`) for note values. Shift is free; a flick with
  Shift glides off-grid; a flick otherwise runs on an unsnapped position and lands on ticks.
- **Step**: wheel and arrows move one tick (`stepGrid`, as one coalesced nudge). Accumulate fractional wheel
  deltas — Windows reports touchpads as many small non-precise deltas.
- **Absolute rail** under the read-out: shows where the value sits in its whole range; click/drag it to set
  directly (also snapping).
- Double-click resets — except where a click opens the text field; say so when that changes.

## Displays that are controls

Kit `graph.h` `Graph` is the usual way now, placed with the page grammar on kit `Page`: `display()` (the
picture in the centre, redrawing while a note sounds), `valueAt(id, label, column, row)` (its values, compact,
two columns of four on the right), `place()` for anything else, and `hba::kit::handle/handleX/handleY(model,
name, param…)` for handles whose dots follow the routes. The product paints what its parameters do (a response, a
transfer, a waveform, a stereo field) into `plot()` and adds handles; each handle moves one or two parameters
(follow the pointer for a frequency, or relative for drive or Q; `place`/`pick` for a point on a line such as a
vowel chart), draws its live modulated position, names its values on hover, takes the right-click menu, wheel,
double-click reset and a carried source. Draw curves with `Trace` (Visage's GPU graph lines, with a resting
ghost when modulation moves them, and `Look::shade` for a spectrum behind). Put the page's values beside it as
compact tapes (`Tape::setCompact`), so the picture is the control and the engraved scale is kept for values that
need it (note-value rates). Tract Form's `ui/src/deck.cpp` uses it on every station page.

`Graph::describe` names what is under the pointer when no handle is near ("Shell mode 3 · 612 Hz, −14 dB",
"The hit −31 dB at 2.4 kHz, 80 ms"): the picture explains itself on hover. Give every picture that shows more
than one thing one.

A measured time-frequency picture (a spectrogram, a hit's anatomy) is a Visage `heatMap` (one GPU quad,
bilinear between the measured cells, coloured through the brush's gradient), not a rectangle per cell: the
rectangles show the grid instead of the sound. Space its columns the way the time axis is spaced (square-root
columns on a square-root axis map linearly across the quad), map dB linearly to the ramp's value, and build the
ramp in OKLCH on the product's hue: dim and nearly clear at the floor, the accent near the top, warm white only at
the loudest. Paint the grid after it (`drawGrid` backs its labels so they read over a bright onset). Strike Body's
`ui/src/stage.cpp` `paintGround`, on the kit's `hba/kit/hit.h` (`paintHeat`, `heatRamp`, `Layer`, `Playhead`) over
the shared measurement `hba/dsp/hit_grid.h`; Kick Stencil's `ui/src/hit_view.cpp` mounts the same pieces.

Kit `play.h` `AuditionPads` (a one-shot product's pads) shows how it plays: a struck pad glows hotter toward its
top, the strike leaves a fading mark where it landed, and the pointer over a pad draws a hairline with the
velocity a press there strikes with (as MIDI, "VEL 99"). Make the pads tall (the deck's height): height is
velocity resolution.

Kit `pads.h` `DragPad`: a transparent frame over a picture that sets one parameter per axis (or the same
one on both), relative or absolute per axis, with its own right-click menu and double-click reset (one undo
step, joining an absolute jump from the first click). HBA-2X9 uses it for: wavetable scrub / swarm detune
(`OscView`), the mix gauges, the filter response as cutoff×resonance (`ResponseView`, measured from the engine's
own filter impulse), the saturator transfer curve, the mono-below marker. Curve editors snap point times to
the grid (sixteenths of the shape's own bars by default; `edit::Gesture::setSnapDivisions`) and heights to
quarter levels (`setValueDivisions`), with both grids drawn.

## Responses (route curves)

Every route has a response map (`hba::dsp::MapCurve`): the source's travel across, what it sends up, joined by
shaped segments; empty is straight through and bit-identical to a route without one. The engines bend the source
by it before the amount (`mapSource`, or a baked `MapTable` where routes run per sample). The kit's
Responses page (`mapping.h` `makeResponsesPage`) shows one source's routes as curves on one axis, the selected one
drawn with its points: drag points (sixteenths across, eighths up; Shift free), double-click adds or
removes one, drag a line to bend it, right-click a point for line / smooth / hold or delete, right-click a route
for straight, copy, paste, invert depth, remove. Its depth is a bipolar bar; nine shapes start it (Straight,
Ease in/out, S-curve, Late, Early, Peak, Steps, Invert). Ways in: a macro's menu ("Edit responses…"), any route's
submenu ("Response…"), the glyph on every matrix row, the matrix page's Responses button. Each press brackets
`beginMatrixEdit`/`endMatrixEdit`, so a click that changes nothing leaves no undo step and a preset load or undo
under an open drag lets go instead of writing into the wrong route.

## Voicing

The kit's `voicing.h`: a product fills `hba::kit::Voicing` with the parameters it has (mode, glide mode, glide,
bend, octave, quality) and gets the standard left-column choices (`voicingColumn`), the glide drawn as a
draggable picture on a time axis that gives short glides room (`glideGraph`), and the summary for the macro bar
(`voicingSummary`) that opens the page through `Context::openVoicing`. Same words, same order, every product.

## Libraries

- **Presets** (kit `library.cpp`; the product measures the fingerprints): tabs All / Favourites / categories; search field (every word must match
  name or category, Escape clears); star on hover or when starred; favourites keyed by category + name, kept in
  the product's user folder outside `Presets/` (a preset named "Favourites" must not collide); starring outside
  the Favourites tab keeps the scroll position; arrow keys load the next/previous shown preset.
- **Shapes** (kit `shapes.cpp`, `shape_banks.cpp`; `motion.md`): about ninety factory shapes in ten banks and the
  player's own, browsed over the modulator's page (click plays and stays open, double-click plays and closes),
  stepped ‹ › from the strip under the values, saved with a name (Save shape), renamed, replaced, deleted and
  starred (factory ones too); a shape made for a length sets it. Re-read the user file before every write (two
  instances), and report a failed write.

## Brand

About page, app icon and wordmark come from the same mark as the editor: the logotype is the mark beside the
name in Inter Medium in the top bar's proportions, in ink, generated by the product's `brand/build.py` (Subprint and HBA-2X9 have only the drawn files). New and ported products' scripts draw only the mark and call the
shared `design/studio/brand.py` (Strike Body, Kick Stencil); Tract Form's predates it and is standalone. The shared one makes the logos for dark, light and
one colour, the outlines, PNGs, the icon tile and `.icns`. The About page uses the kit layout (`hba::host::kitAboutConfig(aspect)`) with the logotype
and the icon's tile, and its text says what the instrument is now — check every claim against the engine. Draw type as outlines (fontTools from
the bundled Inter) so pages need no font; render with `resvg` to check; a test renders the About page and fails
if old colours return (`tests/plugin/PluginTests.cpp`).
