---
name: hba-plugin-editor
description: Build, redesign, port or review the editor (UI/UX) of a Human Being Audio plug-in so it holds up next to Serum, Massive X and Omnisphere and matches the studio's design system — the frame and page grammar, displays that are controls (filter responses, shaper transfers, waveforms, stereo fields drawn from the engine's formulas), every control's behaviour, modulation (matrix, per-route response curves, macros, drag-to-assign, depth shown on controls), the standard voicing section, typed values and snapping, preset browser, LFO shapes, the meter, precision (every picture, meter, value and label measured true against the DSP, with truth tests), and how it behaves inside a DAW (keys, focus, gestures, undo, state, Live's parameter limit). Covers the Visage + JUCE editors of every product in studio.json but Afterbar, or of a new one, including bringing a product onto the studio kit. Use it whenever the work touches a plug-in's editor, controls, pages, visuals, modulation UI, About page or keyboard/mouse behaviour, or when reviewing such a change or checking that what an editor draws matches the sound — even for "just one control" or "make it look better", and even if the user doesn't say "UI". For designing the macros of factory presets, use the hba-preset-macros skill.
---

# HBA plug-in editors

The founder judges a plug-in by what they can see and play in Ableton Live, and they compare it with Serum,
Massive X and Omnisphere. A beautiful picture is not enough: the first time they reach for a familiar pro gesture
(right-click a control, drag an LFO onto a knob, type "2.4k") and it isn't there, the product reads as unfinished.
Everything below was learned redesigning HBA-2X9 (PR #130).
Most of it is now the **studio kit** (`modules/visage-ui`, `hba_studio_kit`, `include/hba/kit/`): derive the
product's model from `hba::kit::TypedModel`, its context from `StudioContext` and its editor from `DeckEditor`
(`products/diptych/ui/` is the plainest whole example), and the controls, menus, macros, matrix, shapes, library,
top bar and harness come with it. Build a product's own stage and deck pages (`kit::PageOf<Context>`) on top. HBA-2X9
keeps its own model and frame for its own modulation system, and remains the design example. Every studio
product is now on the kit; `references/porting.md` records the path Tract Form took and the checklist to follow
for new products. Start every editor task with `references/design-system.md`: where each standard feature lives and what it is called,
so a player who knows one HBA instrument finds everything in the next. And hold everything to
`references/precision.md`: what the editor draws, prints and claims is measured true against the DSP — the
founder expects a review as exacting as Dan Worrall's.

**Greenfield applies ONLY to unreleased products** (those with no release tag and no entry in
`factory/release/fixtures/released-names/`). For every product that has shipped a release tag, the compatibility
rules in `references/host.md` are live and CI-enforced: `factory/release/test_released_names.py` forbids renaming
or dropping shipped parameter, choice or preset names without migration, `factory/release/fixtures/*.vststate`
pins host session recall, and `factory/quality/test_repo_rules.py` requires `presets/programs.txt` to stay
append-only. Only an unreleased product may freely change, reorder or rename parameters, presets and saved state.

## The look

- Expensive, modern, restrained. One novel *functional* hero visual (HBA-2X9's bench: the signal as light whose
  height is frequency) — it shows routing and what the sound is doing, it does not decorate.
- Monochrome chrome (ink on near-black), one accent for "the selected thing", real lighting and depth.
- Rejected, in the founder's words: "too toy like", "like a website dashboard" (cards, label/value rows, thin
  progress bars), and retro hardware pastiche even when they suggested the era ("tried before and cheap").
- Cut helper text and secondary labels beyond each page's role line (the Role line entry in
  `references/design-system.md`); if a screen needs more to make sense, fix the layout.
- Make one flagship view at full finish before branching into variants.

## Table stakes (what a pro reaches for first)

Treat each as required, not polish. Details, edge cases and the HBA-2X9 code for each: `references/controls.md`.

1. **Right-click any control** → what moves it, add a source, depth presets, invert, remove, reset to default.
2. **Modulation you can see**: each control names its sources and draws their reach on itself; hovering a source
   lights everything it moves, hovering a control lights its sources.
3. **Drag a source onto a control** to route it (one undo step). **Alt-drag a control** sets the picked source's depth.
4. **Every continuous parameter is a modulation destination**, LFO rates/depths and effects included.
5. **Assignable macros**: host parameters 0–7 (the first bank Push and Live show), each a matrix source, named
   (by the user or the preset), with a menu of their targets. Every factory preset ships its own eight, written for that sound and
   audited (the `hba-preset-macros` skill and its script).
6. **A big enough matrix** (16 slots), grouped destination menus, a live dot showing each route's current value.
7. **Type a value**: click the number or press Return; read units the way they are shown ("2.4k", "350 ms",
   "-3 dB", "40%", "1/8"). Wire the same parser into the host (JUCE `withValueFromStringFunction`).
8. **Snap to what is drawn**: every tick on a scale is a value it lands on; Shift moves freely; wheel and arrows
   step one tick. Tempo-synced rates are scaled in note values, not Hz.
9. **Displays are controls, and every module has one**: the founder's words were "the roto dials for everything
   doesn't make sense… people are extremely visual". Each page's centre is a picture of what the module does —
   the shaper's transfer, the filter's response over the live spectrum, the waveform, the phase, the mono
   crossover — drawn from the engine's own formulas, with handles you drag (kit `Graph`); its values sit beside
   it as compact tapes. Engraved scales only where the scale itself informs (note-value rates).
10. **Preset browser**: search (every word must match name or category), favourites with a star and a tab, arrow
    keys move through what is shown, a fingerprint per preset. The player's own presets are files they manage from
    the library (import, export, rename, move to the trash, show folder; sub-folders are categories), all through
    `hba/host/preset_library.h`, which `StudioPluginEditor` wires for every product.
11. **Motion the way ShaperBox and Bitwig set the bar** (`references/motion.md`): every modulator's cycle in note
    values with feel, a Speed that steps and stays in sync, swing, phase; its shape on its own bars and beats with
    the playhead, the value now, what it sends after depth and a timeline of the next bars as played; points,
    pencil, line and whole-shape edits; factory shapes in banks and the player's own, saved, starred and
    browsed — all from the kit (`addMotionValues`, `addMotion`) and the shared timing the engine plays.
12. **Brand is current everywhere**: About page, app icon and wordmark match the editor.
13. **Responses**: every matrix route has its own curve over its source's travel, edited on the Responses page
    with every destination of a source on one axis (kit `mapping.h`); from a macro's menu, any route's submenu,
    and a glyph on every matrix row.
14. **The voicing, the same everywhere**: voice mode, portamento, glide (drawn), bend, octave and quality in the
    kit's standard section, summed up at the right end of the macro bar, which opens it (kit `voicing.h`).
15. **An honest meter**: red only for a real over; limiter gain reduction shown on its own; says what it
    measures (sample or true peak, where in the chain).
16. **Pictures measured true**: every response, transfer and crossover drawn is checked against the DSP by a
    test that plays sines through it (`hba/dsp/probe.h`), with the tolerance stated (`references/precision.md`).

## Be a good DAW citizen

Most of the bugs the reviews caught were here. Read `references/host.md` before shipping; the short version:

- Every host gesture begun is ended — on mouse-up, on a second mouse button, on destruction mid-drag, on a
  cancelled mouse-up (window lost focus). One user action is one undo step.
- Keys the editor doesn't use go to the host: Live's computer keyboard must keep playing while the editor has
  focus, held letters must not open macOS's accent picker, Space after a click is Live's transport.
- The focus ring shows only for keyboard focus, as a quiet hairline — never a white box over a clicked control.
- An idle editor (no note, pointer still) does not repaint every tick.
- Saved state keeps its meaning once released (until then the studio is greenfield, above). Keep whole banks of
  eight host parameters for Push, macros first. Every musical control records as automation
  (`docs/Host-Automation.md`).

## Engineering rules that kept it honest

- **One table, two readers.** When the engine and the editor both need a fact (a modulation destination's reach,
  a sync division, the oscillator mix law), put it in the product's core and have both read it — the picture can
  then never disagree with the sound. HBA-2X9: `modDestInfo()` in `core/include/vl/params.h`.
- **Canonical over bespoke.** Before writing a widget or a workaround, check the vendor's own API in the CPM cache
  (`~/.cache/CPM/visage/<hash>/`, `~/.cache/CPM/juce/<hash>/`): Visage's `TextEditor`, `PopupMenu`, palette;
  JUCE parameter attributes. Fix a vendor bug with a patch in `cmake/patches/<os>/`, not a fork.
- **Shared modules change for everyone.** `modules/visage-ui`, `modules/plugin-host` and `modules/core` are used
  by every product. Make behaviour changes there opt-in (HBA-2X9 turns on curve height snapping with
  `Gesture::setValueDivisions`), and say which products a shared fix touches.
- Real-time rules still apply to anything on the audio path (`[[clang::nonblocking]]`, no allocation).
- **Draw what the engine does, not what you assume — and prove it.** Read the DSP before drawing a curve: the
  first Tract Form pictures had a crossover with one high-pass where the engine runs two, and a phase backwards.
  Move the formula into core and call it from both sides, draw a bilinear (TPT) filter at
  `hba::dsp::response::bilinearRatio` so the picture is the digital response up to Nyquist, and add a truth test
  that measures the engine's own filter or shaper with `hba::dsp::probe` against what is drawn.
- **A picture follows everything it draws.** If it draws a modulated parameter it has no handle for, it must
  redraw while a note sounds — otherwise it freezes under modulation, which no still screenshot shows.
- **Hidden work is still work.** A frame on a hidden page ticks: check `isDrawing()` before measuring anything.
- **The editor's thread shows answers, it doesn't work them out.** What `tick()`, a draw or a mouse handler asks (is
  there anything to export, how loud is it) returns a stored answer. Playing the engine or writing a file goes through
  `LatestRender` (`hba/host/latest_render.h`), and a drag starts with a file already written.

## How to work

The loop that worked, in order (commands in `references/verify.md`):

1. Build straight from the request — no specs or plans unless asked. Get a build into Live early and often.
2. After each change: build, run the product's tests, then **drive the editor** with the off-screen harness
   (scripted clicks, drags, typing, Alt/right-click) and **look at the screenshots** — crop to the area that
   changed and read them at full size.
3. Before handing over, run **one independent review of the whole change** (a subagent given the diff, the rules
   above and specific questions), fix every real finding, and say what it found. Reviews here have caught frozen
   pictures, curves that disagreed with the engine, values reachable only by mouse, gesture holes and repaint
   leaks — ask about each.
4. Tell the founder plainly: what changed, any behaviour that was removed or moved (say it first), what was
   checked, and what was not (in Live, real key events, CI). Then land it (`hba-landing-prs`).
5. Live keeps the plug-in it loaded: after an install, ask them to restart Live.

Large changes split well: engine and core work per product to background agents (each building the `engine`
preset, never the dev build you are using), editor work in the foreground. Give each agent the exact semantics,
the files it may touch and the tests it owes; then verify what it reports — rerun its suites and compare preset
renders byte for byte — before building on it.

## References

- `references/design-system.md` — read first for any editor: the frame, the page grammar, the standard
  features and where each lives in every product (voicing, modulators, matrix, responses, macros, library),
  the words to use, and how routes and their response maps work end to end.
- `references/porting.md` — bringing a product onto the kit: engine and core first, the editor's files, the
  page grammar with drawn controls, the tests, and the traps this took.
- `references/motion.md` — modulators: the shared musical time (lengths, feel, speed, swing), the page, the
  editor's tools, the shape banks and the user's library, and the truth tests that hold them.
- `references/controls.md` — the control contract: each table-stakes behaviour, its edge cases, where it lives in HBA-2X9.
- `references/host.md` — gestures, undo, keys and focus, idle repaint, state compatibility, host-typed values.
- `references/precision.md` — the accuracy bar: pictures, meters, values, labels and level measured true, the
  truth tests that hold them, and the review that checks them.
- The `hba-touch-editor` skill — fingers, menus and window sizes on an iPad, which shows the same editor. Read it when
  a change moves, resizes or adds a control, or lays out a stage.
- `references/verify.md` — build/test commands, the harness's script language, screenshots, formatting, CI
  pitfalls, validators, and a review brief template.
