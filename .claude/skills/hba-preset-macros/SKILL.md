---
name: hba-preset-macros
description: Design, revise or audit the eight macros of a Human Being Audio plug-in's factory presets so every preset ships with macros written for its own sound — named for what they do, audible across their whole travel, never jumping the level, resting where the preset sounds as designed, and leaving matrix slots free. Includes a product-agnostic audit script that renders each preset at rest and with each macro at half and full travel and measures the change. Use it whenever presets or macros are involved in Tract Form, HBA-2X9, Strike Body, Kick Stencil, Continuum, Backplane or any HBA instrument or effect — new presets, a new product's bank, "the macros don't do anything", "every preset has the same macros", macro names, assign_macros.py, or checking a bank before release — even if the user only says "presets".
---

# HBA preset macros

A player loads a preset, reaches for the macro bar, and expects eight moves that make *this* sound do
something worth doing. Generic macros ("Macro 1… Macro 8", or the same eight jobs pasted on every preset)
read as unfinished next to Serum, Massive X and Omnisphere banks. The founder noticed exactly that ("there are
no preset macros for the new macros"). HBA-2X9 and Tract Form now ship 72 and 100 presets with macros designed
per preset; this is how that was done and checked.

## What a good bank of macros is

- **Eight per preset, written for that sound.** Names repeat across presets when the job is the same, but no
  two presets should carry the identical eight unless they really are the same instrument.
- **Names**: one capitalised word, at most nine letters, saying what it does here — Throat, Snarl, Wobble,
  Bite, Squelch, Weight, Bloom, Doppler. Not the parameter's name ("Cutoff 1") unless that is the honest word.
- **A loose convention so players orient fast**: macro 1 is the main tone move (usually brightness; a vowel or
  comb where the preset is built on one; "Mellow" when opening does nothing); macro 8 is width or space (echo
  on dry acid presets). The six between are what is most characterful about that preset — its talk, growl,
  movement, coupling, sub, notch, envelope snap. Plucks swap a sustained job for Decay.
- **Audible across the whole travel**, both halves (the audit's rules below). A macro that only does something
  in its last 10% feels broken.
- **No level jumps**: within +3 dB of rest (RMS, peak, the loudest 100 ms) and not below −9 dB RMS. A macro
  that lengthens the note (Decay, Tail, Boom, Release, Ring, Room, Rattle) may raise RMS; its peak still
  counts. Use a small negative Level trim on a route to hold the level steady (Weight: sub up, level
  −0.03…−0.05). Louder sounds better, so a macro that is mostly a level change is not a good macro.
- **Rest is the design**: every macro rests at 0 and the preset at rest renders bit-identical to before. Never
  change a non-macro parameter or the preset's own routes to make a macro work.
- **Free slots for the player**: carrying a source onto a control, Alt-depth and "add source" all need a free
  matrix slot. Leave at least 3 of a 16-slot matrix and 4 of a 32-slot one. Fewer, stronger routes beat many
  weak ones.
- **Responses help**: every route can carry a response curve (`hba::dsp::MapCurve`, see the hba-plugin-editor
  skill's design-system reference). A macro can open the filter over its first half and add drive over its
  second, or step. Use a response instead of a second macro when one move naturally comes after another.

## How to do it

1. **Read the product first**: the root `AGENTS.md` (and the product's own, if it has one), the preset format
   (`presets/*.json`: `macroNames`, `modMatrix` routes `{source, dest, amount[, map]}`, the macro values
   `macro1..8` — at the top level, or nested in `"params"` in products such as Livecut Redux), the
   destinations and their reach (`core/include/.../params.h` or `modulation.h`: `modDestInfo`), and its
   generator `tools/assign_macros.py` (the table that writes every preset's macros; `--rewrite` writes,
   `--check` validates). The script holds only the product's own: its table (or the code that designs each
   preset's macros), the destinations a route may name, its slot count and any rule only it needs. The rest
   comes from `factory/macros_lib.py`: the command line, writing the presets byte for byte, the rules every
   bank keeps (eight named macros resting at 0, every one moving something, amounts in -1..1, free slots,
   known destinations) and the route builders. A rule every product should keep goes there, with its test in
   `factory/quality/test_macros_lib.py`. Keep the generator the single source of truth: change the table, then
   `--rewrite`.
   A product without macros or a matrix yet needs them first (the hba-plugin-editor skill's
   `references/porting.md`, step 1).
2. **Probe** what each destination does in each preset before choosing: render with that destination's route
   pushed and measure it (the audit script, or a one-off variant of it). A big drive move on a preset whose
   fold is dry does nothing; a filter macro on a preset already wide open does nothing — those show up here.
3. **Design** the eight per preset from the probe: the strongest characterful moves first, amounts scaled so
   the sweep stays musical (about ×1.3 on the surviving route when merging two), negative amounts where
   closing is the useful direction.
4. **Audit** the whole bank with `scripts/macro_audit.py` (below), fix every failure, and audit again.
5. **Write and check**: `tools/assign_macros.py --rewrite`, then `--check`; render the old and new presets
   at rest and compare bytes (`--baseline` does this).
6. **Report** per preset the eight names, the weakest and median scores per slot, the worst level moves,
   anything that could not be fixed and why, and what was never listened to (this environment cannot play
   audio; the measures stand in for ears — say so).

This is long, parallel, mechanical work: a good background agent task. Brief it with the rules above, the
product's paths, the audit command, "work on copies in a scratch dir and copy back in one step", "don't build in
products/*/build (copy the renderer)", and ask for the report in step 6. Then verify its claims yourself: rerun
the audit, diff the presets' non-macro keys, and render a sample at rest against the old files.

## The audit script

`scripts/macro_audit.py` (numpy, declared inline: `uv run` fetches it into uv's cache, so it needs `uv` itself
and, the first time, the network). It writes each macro's value into a temporary copy of the preset — at the
top level, or inside `--params-key params` for nested presets — so the product's renderer must read `macroN`
from preset JSON; if no macro changes the render at all, it says so. The renderer must render a **fixed
length**: a one-shot whose length follows its decay would change RMS with every tail macro (drums: a fixed
one-shot or groove phrase, `--length` covers Ring, Room and Rattle).

```bash
uv run .claude/skills/hba-preset-macros/scripts/macro_audit.py \
  --render 'products/tract-form/build/engine/tools/tf-render --preset {preset} --out {wav} --seconds 3 --os 4' \
  --slots 48 --free 4 --params-key params products/tract-form/presets/*.json

uv run .claude/skills/hba-preset-macros/scripts/macro_audit.py \
  --render 'products/hba-2x9/build/engine/tools/vl-render {wav} --preset {preset} --phrase {phrase}' \
  --phrase 'Leads,Plucks=lead;Pads,Keys=chord;*=bass' --slots 32 --free 4 products/hba-2x9/presets/*.json
```

Add `--baseline <dir of the old presets>` to prove rest is unchanged, and `--json report.json` for the numbers.
After an engine change, add `--baseline-render '<the old build's renderer>'` too: the baseline presets render through
the old engine, and each preset that moved at rest reports how far (the same D, attack, fine and level measures).
It prints one line per preset (each macro's score at full travel, `!` where it fails) and the reasons, then the
bank's level at rest: spread, median, quietest and loudest by RMS, peak and the loudest 100 ms. Compare presets
by the loudest 100 ms — whole-file RMS reads a pluck as quieter than a pad because of the silence after it
(Tract Form: 18 dB RMS spread, 5.5 dB by loudest 100 ms). A preset far from the bank's median is a level problem
in the patch, not a macro problem; report it (the hba-plugin-editor skill's `references/precision.md`).

What it measures, and why each exists (each one was needed to judge a real macro fairly):
- **D**: third-octave bands per ~85 ms frame, mid and side, plus an energy-weighted mid term — the general
  "you hear it change" measure. Pass at full ≥ 2.0, half ≥ 1.0, half→full ≥ 0.8.
- **fine**: 1/12-octave bands — a glide or slide moves pitch within one third-octave band, so D misses it.
- **attack**: the first 300 ms at a fine hop — a pitch punch or snap lives only in the onset.
- **band**: the largest move of one band in the averaged spectrum — a notch sweep or a resonance moves one band
  a lot and the average little.
- **level**: RMS, peak and the loudest 100 ms against rest.

Lessons from the first two banks: Weight (sub) macros are the weakest by nature (one or two bands); presets
that are already very wet need heavy Space settings to register; sweeping notches *up* was too weak — sweep
them down into the body while deepening them; a default patch's generic macros can be nearly inaudible (Tract
Form's Coupled Reese: Reach 0.3) — audit the default patch too.
