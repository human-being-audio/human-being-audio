# The HBA editor design system

Every HBA instrument puts the same things in the same places and calls them by the same words, so a player
who knows one knows where to look in the next. A product chooses its hue, its stage and what each deck page
draws; it does not move the furniture. Everything below is built from the studio kit (`modules/visage-ui`,
`hba::kit`); a product that needs something new adds it to the kit, not to itself.

## The frame (1280 × 800 design pixels)

Drawn at 1280 × 800 and shown at a scale (`hba/ui/editor_size.h`): it opens at the largest step up to 100 % that
fits the screen with the DAW's frame (80 % on a 1366 × 768 laptop), the size menu offers 70–200 %, and the size
is kept in the session and, when picked from the menu, for new instances (`hba/host/editor_scale.h`).

| Region | Kit piece | Always holds |
|---|---|---|
| Top bar, 56 px | `top_bar.h` `TopBar` | wordmark (About), preset name with ‹ › and the menu (moved left, then cut short, so it never reaches what sits right of it), Library, the processor's CPU figure (`Model::cpuLoad`), Mutate and its amount (where the product's table marks `mutate` shares), A/B, Undo/Redo, the output meter (red only for a real over; limiter gain reduction as its own mark), and at the right end the editor's size (the size menu, in a plug-in). With fingers the buttons are at least 44 points wide and move left to stay clear of the meter; where that leaves the name less than two fingers' width, its number and category go first, then the CPU figure |
| Stage, 411 px | the product's own | the one signature picture, which is also a control; the modulation source strip (`mod.h` `SourceStrip`) at its top right; stations or plates that open deck pages |
| Deck, 281 px | `page.h` `Page` | the focused page (below) |
| Macro bar, 52 px | `macros.h` | the eight macros (drag the number onto a control to assign; right-click for routes, responses, rename); at the right end the held note and the voicing summary, which opens the voicing |

## A deck page

- **Left column** (`kLeftX`): the eyebrow and title, then the page's choices: token rows, choosers, toggles, and
  a value or two that belong with them (`Page::leftValue`, stacked under the choices; never placed at a fixed y,
  which collides once anything above it moves).
- **Role line** (`Page::setRole`): one plain sentence under the title saying what this part of the instrument is
  for ("The weight and the note: a tone that drops from the strike to its pitch."), true to the DSP and to the
  product's web manual. Every page outside the Motion tab has one (`factory/quality/test_repo_rules.py`). It wraps
  once at the column's width and moves the choices down by a line each: on a full column keep it to one line,
  and look at it at the design size and at 70 %, where its line break can fall on a different word.
- **Centre** (`kCentreX`): the picture, and it is the control: `Page::display()`, a `graph.h` `Graph` with
  handles (a response, a transfer, a waveform, a stereo field), or a kit editor (envelope, curve, matrix,
  responses). It draws what the DSP does, measured (`precision.md`).
- **Right** (`kRightX`): the page's values, `Page::valueAt(id, label, column, row)` — compact tapes, two columns
  of four, typed and dragged; or a second picture. More than eight values: tabs, or a row under the picture.
  Engraved scales (`Page::tape`, stacked in the centre) only where the scale itself is information (note-value
  rates).
- Every continuous value shown anywhere can be typed (a compact tape or a full one), right-clicked for its
  modulation, and dropped on. A value that only a graph handle reaches is a bug.

## Standard features, the same in every product

| Feature | Where | Kit piece |
|---|---|---|
| Voicing: VOICE, PORTAMENTO, GLIDE, BEND, OCTAVE, QUALITY | the page that holds it (Play, Output…), left column, with the glide drawn; the macro bar's summary opens it | `voicing.h` `voicingColumn`, `glideGraph`, `voicingSummary`, `Context::openVoicing` |
| Modulators (LFOs, envelopes, drawn curves) | Motion tabs, one page each: the shape drawn in the centre on its own musical grid with its timeline, LENGTH/SPEED/FEEL/PHASE/SWING/DEPTH on the right, the shape strip under them, the shape browser over the page | `motion.h` `addMotionValues` + `addMotion` (`motion.md`) |
| The matrix | Motion tab after the modulators | `motion.h` `makeMatrixEditor` (a response glyph per row) |
| Responses: each route's curve over its source's travel, every destination of one source on one axis | Motion tab after the matrix; from a macro's menu, a route's submenu, a matrix row's glyph | `mapping.h` `makeResponsesPage`, `Context::openMapping`; maps are `hba::dsp::MapCurve` on every route |
| Macros | macro bar | `macros.h` |
| Preset library with search, favourites, prints | the Library button | `library.h` |

## Product actions: where they go

Every product has actions of its own; put them where the same kind of action sits in every other product.

| Kind | Place | Examples |
|---|---|---|
| An action on the signature picture | on the stage, beside the picture it changes, one undo step | Strike Body's Auto-Align, a scope's freeze |
| Export and drag-out (WAV, MIDI) | the stage's bottom-right corner, a drag handle plus a click to bounce | Strike Body's and Kick Stencil's hit export, Cutline's MIDI |
| Preset-level (replaces the whole patch) | the preset menu in the top bar, one undo step | Randomise, Init |
| Mutate (a variation of the sound you have) | the kit's: the top bar's Mutate and amount, and the preset menu, from the `mutate` share beside each parameter the product marks safe in its own table (never the output, mixes, bypass, voice counts, Quality, out-of-key tuning or latency); the product measures each variation (`Model::mutateLevel`) so it plays within `kMutateMaxRiseDb`, and runs `hba::host::probeMutate` in its plug-in tests | Kick Stencil, Strike Body, HBA-2X9, Tract Form, Subprint, Torus Glide |
| Starting points | a tab in the library, beside the categories | Strike Body's archetypes |
| Audition | pads on the Play page (clicks, never unmodified keys) | articulations, kit slots |
| Layer mute and solo | on each station's plate | Strike Body's body, shell, wire |
| Key mapping (Kit / Chromatic), choke | the voicing column (add the slot to `kit::Voicing` when the first product needs it) | drums |

These are the standard until the founder changes them; a product that needs an action none of these fits adds a
row here first.

## Words

Use these and no others for the same thing: Voice, Portamento, Glide, Bend, Octave, Quality (oversampling),
Depth (a route's amount; a modulator's own depth), Length, Feel (Straight, Dotted, Triplet), Speed (×1.5, ÷2),
Swing, Phase, Shape (a modulator's drawn or built-in cycle), Sync, Retrig, Envelope, Free, Free R, Response (a route's map), Macro, Matrix, Library, Mono below (a crossover under
which the output is mono). Sentence case in menus, small capitals for captions. Quality choices name the
factor they run ("2×", "4×", "8×"), never "Live" or "HQ". A product's own feature never takes one of these
words (a drum product's built-in "macros" are performance parameters; Kick Stencil's "Kit Matrix" is a kit map).

## Modulation, end to end

A route is `{source, destination, amount, map, via}` (where optional `via` scales the route by a second source when `Model::routesVia()` is true; `hba/core/modulation.h`). Its contribution is the source, bent by its response map,
times the amount, times the destination's reach (`hba::dsp::mapSource`; `MapTable` where it is read every
sample). An empty map is straight through, bit-identical to a route without one. Maps are written in preset
and session JSON as `"map": [[x, y, tension, "line"|"smooth"|"hold"], ...]` and only when not empty
(`hba::core::readMapJson` / `writeMapJson`). The response editor draws with the shared curve gesture
(`hba/ui/movement_edit.h`), so points, bends and snapping work as they do on the LFO curves.

## Testing it

Scripted sessions (`script.h`) drive every page and can assert parameters and routes:
`expect route.13.points 3`, `expect route.13.at.0.5 0.5 0.02`, `expect route.13.amount -0.4 0.02`. Each
product's `tests/ui/scripts` run as ctest cases and fail on a gesture left open.
