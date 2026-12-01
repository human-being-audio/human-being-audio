# The control contract

What each table-stakes behaviour means in practice, the edge cases that bit, and where it lives. Most of it is
the **studio kit** (`modules/visage-ui/include/hba/kit/`, sources in `src/kit/`): a product implements
`hba::kit::Model` once and gets these controls and gestures. Product paths are Valence's (`products/valence/`);
Tract Form is the second product on the kit.

## Modulation, end to end

**One source of truth.** A table in the core says, for each matrix destination: which control it moves, how
far a full-depth route moves it (octaves for log-scaled parameters, units otherwise), and whether it is per-voice
or shared. The engine scales routes by it; the editor draws reach from it. `core/include/vl/params.h`
(`modDestInfo`, `modDestFor`); the kit reads it through `kit::Model::reach(param)` (Valence: `ui/src/kit_model.cpp`).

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

**Macros** (kit `macros.cpp`; the product supplies the status line): real host parameters appended as their own bank of eight (Push shows banks of
eight; keep the existing banks where they are). Each is a matrix source. The number disc is the drag handle
(click it to pick the macro for Alt-drag); dragging the rest of the cell sets the value; right-click lists its
targets with depth/invert/remove, rename, set to zero. The name is the user's or the preset's; otherwise it names
itself after its first target ("CUTOFF 1 +2"). Names travel with presets, sessions and undo.

**Factory presets get macros.** One layout across the bank so players learn it once (Valence: Tone, Snarl, Grit,
Motion, Detune/Morph, Weight, Envelope, Space). All start at 0 so each preset sounds as designed; routes add to
what the preset already does (a negative LFO depth deepens negatively). Generate them with a script that also
checks (`tools/assign_macros.py --check`), and add a test that every factory preset has named, routed macros.
Check each macro is audible for the preset's mode — Shape/PW on a Classic VA saw is nearly silent.

**Matrix page** (kit `motion.cpp` `MatrixEditor`; pages of sixteen when a product has more slots): 16 slots in two columns; click source/destination for a
menu (destinations grouped by section), shift/right-click steps back; drag the bar for depth, double-click to
clear; a live dot shows each route's current contribution while sounding.

## Values: typing, snapping, stepping

- **Type** (`Tape::typeValue`, kit `field.cpp` `EditField`): click (not drag) the number, or Return when
  focused. One shared field lent through `Context::editText`, styled with a Visage palette in the editor's ink.
  Commit on Enter or click-away **only if the text changed** (else every click rounds the value), cancel on Escape.
  While the press might still be a click, apply no value — a 1–2 px jitter must not snap the value.
- **Parse** (`core/src/params.cpp` `parseValueText`): read exactly what `formatValue` writes — round-trip test it
  for every unit and special form (Valence's "O1:65%", "50/50", "F1 70", "Center"). Bare numbers on time scales
  above the range in seconds are milliseconds. Pass the same parser to JUCE so a host's typed entry works.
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

Kit `pads.h` `DragPad`: a transparent frame over a picture that sets one parameter per axis (or the same
one on both), relative or absolute per axis, with its own right-click menu and double-click reset (one undo
step, joining an absolute jump from the first click). Valence uses it for: wavetable scrub / swarm detune
(`OscView`), the mix gauges, the filter response as cutoff×resonance (`ResponseView`, measured from the engine's
own filter impulse), the saturator transfer curve, the mono-below marker. Curve editors snap point times to
sixteenths and heights to quarter levels, with both grids drawn (`modules/visage-ui` `edit::Gesture`,
opt-in `setValueDivisions`).

## Libraries

- **Presets** (kit `library.cpp`; the product measures the fingerprints): tabs All / Favourites / categories; search field (every word must match
  name or category, Escape clears); star on hover or when starred; favourites keyed by category + name, kept in
  the product's user folder outside `Presets/` (a preset named "Favourites" must not collide); starring outside
  the Favourites tab keeps the scroll position; arrow keys load the next/previous shown preset.
- **LFO shapes** (kit `shapes.cpp`, `factoryShapes()`): factory shapes as thumbnails (pumps, wobs, ducks, gates, ramps,
  stutters…), the user's own after them, a + tile to save the lane's curve; right-click yours to replace or
  delete. Re-read the user file before every write (two instances), and report a failed write.

## Brand

About page, app icon and wordmark come from the same mark as the editor. Draw type as outlines (fontTools from
the bundled Inter) so pages need no font; render with `resvg` to check; a test renders the About page and fails
if old colours return (`tests/plugin/PluginTests.cpp`).
