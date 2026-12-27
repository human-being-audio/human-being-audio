---
name: hba-shared-platform
description: Build a Human Being Audio product on the shared platform in `modules/`, extend that platform, or move code several products repeat into it — what a product's processor, editor model, presets, matrix, Motion rows, editor and tests derive from instead of writing their own, how to prove a consolidation changed no saved byte, sound, session or picture, and what a change to a shared header owes every product. Use it whenever starting a new product, writing a helper, base class or test that may already exist in `modules/`, de-duplicating code across products, changing anything under `modules/`, splitting a multi-product change across agents, or measuring the platform (`docs/architecture.html`), even when the request names only one product.
---

# HBA shared platform

Every studio product stands on one platform: what all plug-ins do alike lives once in `modules/`, and a
product's own folder holds its sound, its pictures and its file formats. Two failures cost the most here. A helper
written inside a product when the platform already has it is a second **copy** that drifts from the first. A shared
change that alters one product's saved bytes silently breaks every session and preset that product has ever saved.
This skill is how to stay clear of both.

## Where things live

- **The catalogue** is `modules/AGENTS.md`: every shared header and what it does.
- **The measured map** is `docs/architecture.html`: per layer, what is shared, what each product still writes for
  itself, the roadmap, and in its header the method that measured it. It dates from 2026-12-12 and 26 products:
  Afterbar, Varactor, Hatflux and Kindred came later, so count again (`git grep`, `git ls-files`) before you rely on
  a figure or on which products still have their own copy.
- **Each base explains itself**: its header opens with what a product supplies. Read that comment before copying
  another product's use of it.

The headers sit in `modules/core/include/hba/core/`, `modules/plugin-host/include/hba/host/` (with what needs no
JUCE in `modules/plugin-host/core/include/hba/host/`), `modules/visage-ui/include/hba/kit/` and
`modules/dsp/include/hba/dsp/`.

### A product's skeleton

Diptych (`products/diptych/`) is the plainest whole example: copy its layout for a new product. It is an effect
with no voices, tempo, audio files or Mutate, so for those rows read Nitride (voices, tempo, Mutate) and Hitglide
(dropped audio).

| Product file | Derives from or calls | Header |
|---|---|---|
| `plugin/src/PluginProcessor.h` | `StudioProcessor<PluginProcessor>`; host parameters from `makeParameterLayout(table)` | `studio_processor.h`, `parameters.h` |
| `plugin/src/PluginModel.h` | `StudioPluginModel<ui::Model, PluginProcessor, ParamId>` | `studio_plugin_model.h` |
| `plugin/src/PluginEditor.h` | `StudioPluginEditor`, with the About page from `kitAboutConfig` | `plugin_editor.h`, `about_page.h` |
| `plugin/src/RouteStore.h` | `RouteStore<RouteCodec>`: the matrix's routes and the macros' names in the session | `route_store.h` |
| `plugin/src/Presets.h` | `using Presets = StudioPresetBank<PresetTraits>` | `studio_preset_bank.h` |
| `core/src/preset.cpp` | `PresetCodec<Format>` | `preset_codec.h` |
| `core/include/<ns>/modulation.h` | `using Matrix = ModMatrix<ParamId, ModSource, kParams, kModSources, slots>` | `matrix.h`, `modulation.h` |
| `core/include/<ns>/params.h` | Motion lane rows from `laneRows`; lane fields cast with `laneField` | `lane_params.h`, `motion.h` |
| `ui/include/<ns>/ui/model.h` | `TypedModel<Model, Kit>` | `typed_model.h` |
| `ui/src/theme.h` | `Context : StudioContext<Model, Focus>` | `studio_context.h` |
| `ui/src/editor.cpp` | `Editor::Impl : DeckEditor<Context>` | `deck_editor.h` |
| `ui/tools/snapshot.cpp` | `runSnapshotMain` | `snapshot_main.h` |
| effect plumbing | `StereoAnalysisChannel`, `StereoDryDelay`, `MonoInputWidener` | `stereo_analysis_channel.h`, `dry_delay.h`, `effect_buses.h` |
| tempo and position (not Diptych) | `readHostTransport` | `host_transport.h` |
| voices (not Diptych) | `Adsr`, `chooseVoice` | `adsr.h`, `voice_allocator.h` |
| dropped or imported audio (not Diptych) | `loadAudioFile` | `audio_file_loader.h` |
| tests | `hba_product_tests(<NS>)` in CMake, which also runs the shared host suite against the plug-in; `HBA_PARAMETER_REFERENCE_TESTS`; the render-quality and mono-to-stereo probes; `probeMutate` where the product has Mutate | `hba/core/test/parameter_reference.h`, `modules/plugin-host/testing/include/hba/host/` |

The values, units and typed text of every parameter come from the product's one table through `value_text.h`, so
the host, the editor and the manual read alike.

### Where a product keeps its own

A product keeps its own copy where the shared one would change something it has already saved or played: preset
or session bytes, host parameter order (saved automation), preset keys, its sound, or a document model the base
lacks. Leave these as they are unless the ticket is a format change the founder has decided:

- HBA-2X9: its own modulation system, editor model, codec and editor frame.
- Livecut Redux: its own state reading (it checks a format attribute), plug-in model and preset bank.
- Cutline: its own Motion rows (its `Length` and `Send` keys) and a host order that mixes setup parameters in.
- Kick Stencil and Strike Body: two one-shot hit envelopes and a single LFO on `hba/dsp/lane_math.h`
  rather than Motion lanes.
- Backplane, Phase Weld, Cutline, Subprint and Strike Body: the older `Matrix.{h,cpp}` instead of
  `RouteStore`, because they save the macros' names as newline-joined text and recall default routes when an old
  session has none.

Two clip curves in `modules/dsp`, `softS1Limit` (`svf.h`) and `softClip` (`limiter.h`), sound different: they are
two functions, not one function twice. `docs/architecture.html` lists the rest of what each product still
wrote on 2026-12-12, with the reason.

## Moving code onto the platform

Each step ends when its condition holds.

1. **Measure before.** Count the lines of every copy, and `git grep` the pattern you will remove, at the base
   commit. Done when the before-numbers for the ticket are written down: the founder judges a consolidation by them.
2. **Sort every difference.** Diff the copies against each other. Each difference is incidental (names, statement
   order, a clamp a caller already does) or **carried**: it reaches a saved file, the audio, the host (parameter
   order, programs, automation) or a picture. Unify the incidental ones. Give a carried one a traits hook, or leave
   that product on its own copy and write down why. Ground framework claims in the pinned sources under
   `~/.cache/CPM/`. For example, JUCE's `convertFrom0to1` clamps before a custom range function runs, so the
   products' own clamps could go. Done when every difference has a verdict.
3. **Shape it deep.** One header with a small interface, several real callers today, and traits for what
   legitimately differs. A product can break an invariant the shared code relies on, for example a lane-field
   enum numbered differently from `laneField`'s: hold each such invariant with a `static_assert` whose message says
   what to do. A knob no caller turns does not belong in it.
4. **Pilot, then roll out.** Move one product and prove it, then the rest one by one, committing after each.
5. **Prove nothing moved.** Use every proof that covers what the code touches:
   - Presets and sessions: compile the old and the new code into one scratch program, feed it every factory preset
     plus variants, and compare the output bytes.
   - Parameter tables: dump them from both versions and diff.
   - Audio: render every preset with the product's CLI renderer at the base and at the head, and compare the WAVs
     byte for byte. Compare test signals and library fingerprints sample for sample.
   - Pictures: run each product's `<ns>-ui-snapshot` over every script in its `tests/ui/scripts` (what its
     `ui.script.*` tests run) at the base and at the head, keeping the PNGs, at `--display-scale 1` and `2`
     (a change to text or layout can differ at one only). The exit codes must match.
     The only PNG differences allowed are known noise: library fingerprint bars that fill in asynchronously, and
     a 1/255 rounding.

   Done when every product touched has a proof, or a stated reason why none applies. A difference you cannot
   explain is a behaviour change. Either keep that product's copy, or list it in the PR as a visible change and
   say so first.
6. **Register it.** Name the header on its own sub-bullet under its module in `modules/AGENTS.md`, in the same style, list it
   in its module's `CMakeLists.txt` where that file names its headers (a repo rule checks that list), and start the
   file with the SPDX line. Put its tests in the modules suite (`modules/CMakeLists.txt`), or in a product's plug-in
   tests when they need JUCE (Hitglide builds `modules/plugin-host/tests/AudioFileLoaderTests.cpp`). Test-only helpers
   go in `hba_core_testing` or `hba_plugin_host_testing`, which no plug-in ships. Delete each product's copy and the
   tests the shared suite now runs; keep the product's own expectations.
7. **Build everything it reaches** (next section).
8. **Measure after** with the same commands, and put the numbers on the ticket and in the PR. When a project
   closes, refresh `docs/architecture.html` with the method in its header: it reproduces the old figures before
   it measures new ones.

## What a shared change owes

- **Report who it reaches**, built or not: end with the products that use what you changed and what a player notices
  in each. `git grep -l 'curve_ops.h' -- products modules` finds them; follow a shared header that includes it.
- Every product builds against `modules/`. Build and test every product's dev preset, one product at a time: a
  dev build takes about 1.5 GB, so delete each build folder once it passes. Also run:
  - each product's engine preset, for an engine change;
  - the modules suite;
  - `factory/showcase` and `research/`, which compile engines, when an engine API changes;
  - `npm test` in `web/`, when presets, `parameters.json` or quoted code move;
  - the repo rules.
- Ordinary pull requests run Linux checks, and for C++ build the changed products, a sample of the rest, Livecut Redux
  and the modules on Windows without running their tests. The merge queue and main build and test every affected
  product on Linux, Windows and macOS. A shared header can select every product on all three platforms.
  Before pushing module code, `python3 factory/quality/probe.py <file.cpp> --check` compiles a file that includes the
  changed header with CI's clang 22. Give it `--product` and an engine's source for a product you touched and one you
  did not. For JUCE-side code use clang 22's `-fsyntax-only` with the flags from the build's `compile_commands.json`.
- Builds in several worktrees share ccache by themselves: configuring writes `ccache.conf` in the build folder. Leave
  `CCACHE_BASEDIR` unset, because configuring with it set writes no file.
- A behaviour change in shared code is opt-in per product unless the ticket changes them all.

## A multi-product change across agents

Split the work by ticket, not by product: each ticket's agent moves one pattern across every product. Every agent
works in its own worktree from one base commit. The orchestrating session alone pushes, opens PRs, comments on
Linear and watches the queue. Brief each agent from `references/agent-brief.md`. Check each report yourself before
merging its branch: rerun the suites it names and compare the bytes it claims are unchanged. Merge the branches
into one PR, so the queue builds every product once instead of once per ticket. To land it, use the
`hba-landing-prs` skill.

The harness locks each agent's worktree. Once the combined PR is on main, and each worktree is clean with its
branch's head in the combined PR's branch (`git merge-base --is-ancestor <agent-branch> <PR branch>`), run
`git worktree unlock` and then `git worktree remove` without `-f`. Git still
refuses any worktree that holds unsaved work.
