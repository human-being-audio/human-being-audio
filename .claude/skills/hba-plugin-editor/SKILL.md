---
name: hba-plugin-editor
description: Build, redesign or review the editor (UI/UX) of a Human Being Audio plug-in so it holds up next to Serum, Massive X and Omnisphere — the look, every control's behaviour, modulation (matrix, macros, drag-to-assign, depth shown on controls), typed values and snapping, preset browser, LFO shape libraries, and how it behaves inside a DAW (keys, focus, gestures, undo, state). Covers the Visage + JUCE editors of every studio product (Tract Form, Pole Field, Cutline, Torus Glide, Strike Body, Livecut Redux, Datum, Lineage, Prism Vein, Ligature, Valence or a new one). Use it whenever the work touches a plug-in's editor, controls, modulation UI, presets/macros, About page or keyboard/mouse behaviour, or when reviewing such a change — even for "just one control" or "make it look better", and even if the user doesn't say "UI".
---

# HBA plug-in editors

The founder judges a plug-in by what they can see and play in Ableton Live, and they compare it with Serum,
Massive X and Omnisphere. A beautiful picture is not enough: the first time they reach for a familiar pro gesture
(right-click a control, drag an LFO onto a knob, type "2.4k") and it isn't there, the product reads as unfinished.
Everything below was learned redesigning Valence (PR #130); its editor is the worked example to copy from.
Most of it is now the **studio kit** (`modules/visage-ui`, `hba_studio_kit`, `include/hba/kit/`): implement
`hba::kit::Model` for the product (by forwarding from its typed model, as `products/valence/ui/src/kit_model.cpp`
does), build the editor on `kit::Shell`, and the controls, menus, macros, matrix, shapes, library, top bar and
harness come with it. Build a product's own stage and deck pages (`kit::PageOf<Context>`) on top. Tract Form is the
second product on it.

## The look

- Expensive, modern, restrained. One novel *functional* hero visual (Valence's bench: the signal as light whose
  height is frequency) — it shows routing and what the sound is doing, it does not decorate.
- Monochrome chrome (ink on near-black), one accent for "the selected thing", real lighting and depth.
- Rejected, in the founder's words: "too toy like", "like a website dashboard" (cards, label/value rows, thin
  progress bars), and retro hardware pastiche even when they suggested the era ("tried before and cheap").
- Cut helper text and secondary labels; if a screen needs them to make sense, fix the layout.
- Make one flagship view at full finish before branching into variants.

## Table stakes (what a pro reaches for first)

Treat each as required, not polish. Details, edge cases and the Valence code for each: `references/controls.md`.

1. **Right-click any control** → what moves it, add a source, depth presets, invert, remove, reset to default.
2. **Modulation you can see**: each control names its sources and draws their reach on itself; hovering a source
   lights everything it moves, hovering a control lights its sources.
3. **Drag a source onto a control** to route it (one undo step). **Alt-drag a control** sets the picked source's depth.
4. **Every continuous parameter is a modulation destination**, LFO rates/depths and effects included.
5. **Assignable macros**: real host parameters in their own bank, each a matrix source, named (by the user or the
   preset), with a menu of their targets. Factory presets ship with macros assigned and named.
6. **A big enough matrix** (16 slots), grouped destination menus, a live dot showing each route's current value.
7. **Type a value**: click the number or press Return; read units the way they are shown ("2.4k", "350 ms",
   "-3 dB", "40%", "1/8"). Wire the same parser into the host (JUCE `withValueFromStringFunction`).
8. **Snap to what is drawn**: every tick on a scale is a value it lands on; Shift moves freely; wheel and arrows
   step one tick. Tempo-synced rates are scaled in note values, not Hz.
9. **Displays are controls**: drag the wavetable to scrub, the filter curve as an XY pad, the transfer curve for
   drive, envelope nodes, curve points that snap to a visible grid.
10. **Preset browser**: search (every word must match name or category), favourites with a star and a tab, arrow
    keys move through what is shown, a fingerprint per preset.
11. **Shape library** for drawable LFOs: factory shapes as thumbnails, save/replace/delete your own.
12. **Brand is current everywhere**: About page, app icon and wordmark match the editor.

## Be a good DAW citizen

Most of the bugs the reviews caught were here. Read `references/host.md` before shipping; the short version:

- Every host gesture begun is ended — on mouse-up, on a second mouse button, on destruction mid-drag, on a
  cancelled mouse-up (window lost focus). One user action is one undo step.
- Keys the editor doesn't use go to the host: Live's computer keyboard must keep playing while the editor has
  focus, held letters must not open macOS's accent picker, Space after a click is Live's transport.
- The focus ring shows only for keyboard focus, as a quiet hairline — never a white box over a clicked control.
- An idle editor (no note, pointer still) does not repaint every tick.
- Saved state keeps its meaning: append to enums and parameter lists, never reorder; older sessions and presets
  load. Keep whole banks of eight host parameters for Push.

## Engineering rules that kept it honest

- **One table, two readers.** When the engine and the editor both need a fact (a modulation destination's reach,
  a sync division, the oscillator mix law), put it in the product's core and have both read it — the picture can
  then never disagree with the sound. Valence: `modDestInfo()` in `core/include/vl/params.h`.
- **Canonical over bespoke.** Before writing a widget or a workaround, check the vendor's own API in the CPM cache
  (`~/.cache/CPM/visage/<hash>/`, `~/.cache/CPM/juce/<hash>/`): Visage's `TextEditor`, `PopupMenu`, palette;
  JUCE parameter attributes. Fix a vendor bug with a patch in `cmake/patches/<os>/`, not a fork.
- **Shared modules change for everyone.** `modules/visage-ui`, `modules/plugin-host` and `modules/studio-ui` are
  used by every product. Make behaviour changes there opt-in (Valence turns on curve height snapping with
  `Gesture::setValueDivisions`), and say which products a shared fix touches.
- Real-time rules still apply to anything on the audio path (`[[clang::nonblocking]]`, no allocation).

## How to work

The loop that worked, in order (commands in `references/verify.md`):

1. Build straight from the request — no specs or plans unless asked. Get a build into Live early and often.
2. After each change: build, run the product's tests, then **drive the editor** with the off-screen harness
   (scripted clicks, drags, typing, Alt/right-click) and **look at the screenshots** — crop to the area that
   changed and read them at full size. Every script must end with zero open gestures.
3. Format exactly the lines you changed (clang-format also checks JSON in CI), and mind Windows: `getenv`,
   `sscanf` and friends are build errors there.
4. Before handing over, run **one independent review of the whole change** (a subagent given the diff, the rules
   above and specific questions), fix every real finding, and say what it found.
5. Tell the founder plainly: what changed, any behaviour that was removed or moved (say it first), what was
   checked, and what was not (in Live, real key events, CI). End with one question.
6. Live keeps the plug-in it loaded: after an install, ask them to restart Live.

## References

- `references/controls.md` — the control contract: each table-stakes behaviour, its edge cases, where it lives in Valence.
- `references/host.md` — gestures, undo, keys and focus, idle repaint, state compatibility, host-typed values.
- `references/verify.md` — build/test commands, the harness's script language, screenshots, formatting, CI
  pitfalls, validators, and a review brief template.
