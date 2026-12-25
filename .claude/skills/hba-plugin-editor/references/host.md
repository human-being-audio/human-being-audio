# Living inside a DAW

The independent reviews of the HBA-2X9 editor found most of their bugs here. None of these show up in a
screenshot; all of them show up in a session.

## Host gestures

The host sees a parameter edit as begin → set… → end (`model.begin/set/end`; HBA-2X9's `PluginModel` maps them
to JUCE's `beginChangeGesture`/`endChangeGesture` and records an undo boundary at begin).

- **Balanced, always.** End on mouse-up; in the destructor if the editor closes mid-drag; when a second mouse
  button arrives mid-drag (Visage delivers it to the same frame — ignore the second `mouseDown`, and end only on
  the release of the button that started it); on a cancelled mouse-up (`e.isCancelled()`, sent when the window
  loses focus mid-press).
- **Never nested.** A control still gliding after a flick holds its gesture open; anything else that takes the
  same parameter (a display, the macro bar, a plate on the bench) calls `context.settle(id)` first. A wheel notch
  during a drag is ignored. A side parameter opened mid-drag uses `beginJoined` (no new undo step) and only once
  the hand clearly moves that way — every drag touching it would flatten its automation in Touch/Latch.

## Undo

- One user action is one undo step. Pairs use `beginPair`; a menu action calls `beginMatrixEdit` once; a reset
  on an XY pad is one step for both parameters; a double-click whose first click already jumped a value joins
  that step (`beginJoined`) instead of adding another. An action that sets many parameters (an auto-align, a
  randomise) opens the first with `begin` and the rest with `beginJoined`, sets them, and ends them all; one
  that replaces the whole state (Mutate, loading a starting point) goes through the product's history the way
  a preset load does.
- Don't record empty steps: skip the commit when nothing changed (same menu choice, unchanged text, depth
  dragged back to zero on a route you just created).
- Anything the user can change that the preset carries belongs in the undo snapshot (HBA-2X9's
  `HistorySnapshot`: parameters, curves, matrix, preset name, macro names).

## Keys and focus

- **Keys you don't use go to the host.** Live's computer keyboard must keep playing notes while the editor has
  focus. Controls consume only what they use (arrows to step, Return to type).
- **Product shortcuts take no unmodified letter and never Space.** Space is the host's transport; letters are
  Live's computer keyboard (A–K row notes, W E T Y U O P sharps, Z/X octave, C/V velocity). Audition with
  clicks and pads; a product shortcut on digits or letters works only while one of its own controls has keyboard
  focus, and the same action exists as a click.
- **No macOS text input unless a text field has focus.** Visage's macOS view sent every key through the text
  system, so a held "A" opened the accent picker; the repo patches it
  (`cmake/patches/macos/visage-1.0.0-macos-key-passthrough.patch`: nil `inputContext` and no
  `interpretKeyEvents` unless `hasActiveTextEntry()`).
- **Focus cue only for keyboard focus** (`hba::ui::FocusVisibility`, used by the shared parameter and button
  bases): a click hides it and is remembered across the window losing/regaining focus; using the keyboard on the
  control shows it. A clicked button leaves Return and Space to the host (Space is the transport).

## Repaint discipline

An idle editor — no note sounding, pointer still — must not repaint every tick. Give each control a cheap
"what I last drew" key (value, routes, hover state, sounding flag) and redraw only when it changes; include the
transition edges (redraw once when sound stops, when a carry ends). Measure: the harness's `time N` command
reports milliseconds per ticked-and-drawn frame, sounding and idle (HBA-2X9: ~1.9 ms sounding, ~0.27 ms idle).

## What a host shows

- **Every musical control records as automation, however many there are.** The macros come first (parameters 0–7).
  Only a setting with a non-musical or non-realtime effect is excluded, by name in the product's `hostTable` call
  (`hba/core/automation.h`) and in `docs/Host-Automation.md`'s table. Ableton Live opens an empty device panel when a
  plug-in has more than 64 automatable parameters, so each product ships a Live default and Rack that fill it
  (`factory/release/live_layouts.py`, from the `featured` flags).
- **The host's program list is the factory bank** (`hba/host/host_programs.h`: `HostPrograms programs{*this,
  presets};` after the processor's presets, and the five program calls forward to it). Its order is
  `presets/programs.txt`, append-only, a renamed file's line changed in place (a repo rule). A pick loads as the
  library does (one undo step with the editor open); picking the current program does nothing, so a reloaded session
  is never overwritten. With the editor closed only the presets object loads: whatever else the model's `loadPreset`
  does to the processor goes in a third argument (`[this] { exporter.invalidate(); }`, so a finished render is never
  dragged out under the next preset's name), or in a product's own `Bank` when it must come first (Torus Glide lets
  go of a key switch). A preset the product refuses must be refused on both paths, its `Bank` and its model's
  `loadPreset`: the program then stays where it was and the host is
  told. A VST3 host never re-picks the program already reported (JUCE's wrapper drops it).
- **Live counts automatable parameters, and JUCE's VST3 Program parameter would be one.** With more than one
  program, JUCE's VST3 wrapper adds a Program parameter that is not in `getParameters()`; stock JUCE marks it
  automatable. Measured in Live 12: HBA-2X9 (64 automatable of about 98) showed all 64 without a program list and an
  empty panel with one. `hba_add_juce` runs the CMake script in `cmake/patches/juce/` as JUCE's patch step so the
  Program parameter is not automatable (a program change loads a whole preset, nothing a host should automate), and
  its configure fails if the JUCE it compiles still marks it automatable. A new JUCE needs the script remade; a
  `.patch` would not do, as the `patch` on Windows runners cannot apply a hunk to JUCE's CRLF sources.
- **MIDI learn moves a parameter on the audio thread.** `hba/host/midi_learn.h`: the processor derives from
  `MidiLearnHost`, holds `hba::host::MidiLearn learn_{*this, {<the CCs it plays: kModWheelCc, kSustainCc,
  kSlideCc>}, {<parameters no controller may move, each with why>}};` declared after `state`, calls
  `learn_.process(midi)` first in `processBlock`, before any early return, and an effect calls it first in its
  `processBlockBypassed` too (an instrument's bypass is `StudioProcessor`'s, which plays the block unheard);
  `learn_.save(tree)` into the tree `getStateInformation` writes
  and `learn_.restore(session)` after `replaceState`; its `PluginModel` returns `&processor_.midiLearn().table()`
  from `midiLearn()`. The message that completes a learn moves nothing, and a sustain-off (hosts send one on stop)
  never completes one; each later one is snapped to the parameter's steps and, when that changes it, stored with the
  parameter's own `setValue`, which tells no one, so a render plays the same moves and the engine reads the move in
  that block (`test_repo_rules.py` holds every read to the parameter's own value, not APVTS's copy). A timer then tells
  the host on the message thread, one gesture per burst (begin, `setValueNotifyingHost`, end), and `save`/`restore`
  give a session saved or loaded before it runs the value that plays, or the session's own. Telling the host from
  the audio thread would run the wrappers' listeners there. Whether a host records the move as automation is not
  measured, so never promise it. A parameter the host does not automate is refused (its listeners may post
  messages), and so is one whose every step does heavy work (Torus Glide's `voicingPack`); the menu shows the refusal
  greyed. The table is the session's, never a preset's or a history step's. A CC the product plays must be in the
  reserved list (`test_repo_rules.py` holds each list to the product's MIDI handling); the manual names them from
  `PLAYED_CCS` in `web/lib/manuals/kit.ts`, which a web test holds to the header. A model that returns no table shows
  no learn items.
- **The meter is red only for a real over** (a peak at 0 dBFS). A limiter catching peaks under its ceiling is
  normal for a hot bass preset and gets its own gain-reduction mark; painting it red made every Tract Form
  preset look like it was clipping.

## State that keeps its meaning

**Applies to every product with a shipped release tag** (enforced by `factory/release/test_released_names.py`,
`factory/release/fixtures/*.vststate`, and the append-only `presets/programs.txt` rule in
`factory/quality/test_repo_rules.py`). Only an unreleased product (no release tag or released-names fixture) is
greenfield and may freely reorder, rename and change parameters, presets and saved state.

- Append to enums and parameter lists; never reorder or renumber. Plugin state may store indices; presets store
  names — both must keep loading. Clamp indices on load; start from defaults so shorter old data leaves the rest
  off (test it by loading old data into an instance that already has the newer slots in use).
- Host parameters: keep whole banks of eight (Push), macros first (0–7), and every musical control automatable
  (above). Assert the order in core.
- Things the user owns across sessions (favourites, saved shapes) live in
  `~/Music/Human Being Audio/<Product>/<Folder>/` (`hba::host::studioUserDirectory`); re-read before each write.

## Host-typed values

Give each continuous JUCE parameter the product's parser with
`AudioParameterFloatAttributes::withValueFromStringFunction` — the shared `hba::host::makeParameterLayout`
overload takes a `parseValue(spec, text) -> std::optional<float>` for this. Test it through
`getValueForText("2.4k")`.
