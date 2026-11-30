# Living inside a DAW

The independent reviews of the Valence editor found most of their bugs here. None of these show up in a
screenshot; all of them show up in a session.

## Host gestures

The host sees a parameter edit as begin → set… → end (`model.begin/set/end`; Valence's `PluginModel` maps them
to JUCE's `beginChangeGesture`/`endChangeGesture` and records an undo boundary at begin).

- **Balanced, always.** End on mouse-up; in the destructor if the editor closes mid-drag; when a second mouse
  button arrives mid-drag (Visage delivers it to the same frame — ignore the second `mouseDown`, and end only on
  the release of the button that started it); on a cancelled mouse-up (`e.isCancelled()`, sent when the window
  loses focus mid-press).
- **Never nested.** A control still gliding after a flick holds its gesture open; anything else that takes the
  same parameter (a display, the macro bar, a plate on the bench) calls `context.settle(id)` first. A wheel notch
  during a drag is ignored. A side parameter opened mid-drag uses `beginJoined` (no new undo step) and only once
  the hand clearly moves that way — every drag touching it would flatten its automation in Touch/Latch.
- The off-screen harness counts open gestures and fails a script that ends with any open: keep that green.

## Undo

- One user action is one undo step. Pairs use `beginPair`; a menu action calls `beginMatrixEdit` once; a reset
  on an XY pad is one step for both parameters; a double-click whose first click already jumped a value joins
  that step (`beginJoined`) instead of adding another.
- Don't record empty steps: skip the commit when nothing changed (same menu choice, unchanged text, depth
  dragged back to zero on a route you just created).
- Anything the user can change that the preset carries belongs in the undo snapshot (Valence's
  `HistorySnapshot`: parameters, curves, matrix, preset name, macro names).

## Keys and focus

- **Keys you don't use go to the host.** Live's computer keyboard must keep playing notes while the editor has
  focus. Controls consume only what they use (arrows to step, Return to type).
- **No macOS text input unless a text field has focus.** Visage's macOS view sent every key through the text
  system, so a held "A" opened the accent picker; the repo patches it
  (`cmake/patches/macos/visage-1.0.0-macos-key-passthrough.patch`: nil `inputContext` and no
  `interpretKeyEvents` unless `hasActiveTextEntry()`).
- **Focus cue only for keyboard focus** (`hba::ui::FocusVisibility`, used by the shared parameter and button
  bases): a click hides it and is remembered across the window losing/regaining focus; using the keyboard on the
  control shows it. A clicked button leaves Return and Space to the host (Space is the transport).
- Don't call `requestKeyboardFocus()` from `mouseDown`: Visage already focuses a clicked frame that accepts
  keystrokes and reports it as a click.

## Repaint discipline

An idle editor — no note sounding, pointer still — must not repaint every tick. Give each control a cheap
"what I last drew" key (value, routes, hover state, sounding flag) and redraw only when it changes; include the
transition edges (redraw once when sound stops, when a carry ends). Measure: the harness's `time N` command
reports milliseconds per ticked-and-drawn frame, sounding and idle (Valence: ~1.9 ms sounding, ~0.27 ms idle).

## State that keeps its meaning

- Append to enums and parameter lists; never reorder or renumber. Plugin state may store indices; presets store
  names — both must keep loading. Clamp indices on load; start from defaults so shorter old data leaves the rest
  off (test it by loading old data into an instance that already has the newer slots in use).
- Host parameters: keep whole banks of eight (Push). Valence asserts `kParamCount == 72` with the reason.
- Things the user owns across sessions (favourites, saved shapes) live in
  `~/Music/Human Being Audio/<Product>/<Folder>/` (`hba::host::studioUserDirectory`); re-read before each write.

## Host-typed values

Give each continuous JUCE parameter the product's parser with
`AudioParameterFloatAttributes::withValueFromStringFunction` — the shared `hba::host::makeParameterLayout`
overload takes a `parseValue(spec, text) -> std::optional<float>` for this. Test it through
`getValueForText("2.4k")`.
