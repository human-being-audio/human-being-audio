# Human Being Audio — Monorepo Guide

## Rule Zero — Originality by Design

**Invent first. Engineer meticulously. Make it worth hearing.**

Before recommending a new product, apply [Rule Zero](docs/PRODUCT.md#rule-zero). Name the original contribution, compare it with the strongest alternatives and explain what it gives anyone who works by ear. If the difference cannot justify a separate product, recommend a preset, an existing product change, a shared capability, further research or stopping.

## How work goes here

These come before any general skill or plug-in workflow, superpowers included.

- **The request is the brief.** Read the code, make the change, test it. Brainstorming, a design document, a written plan or a debugging checklist is for a request that asks for one.
- **Take your own recommendation.** Where a question is open, choose, do it and say why. Bring the owner only what is theirs: a release, money, an account or credential, a file only they have, or a request whose readings lead to different products.
- **Fix what you find.** A fault you are sure of goes in this change, or in a pull request of its own if it is unrelated. The plug-ins have no users yet, so a fix may change how a factory preset sounds: say what moved.
- **Look next door.** Products began as copies of each other. When you fix a fault in one, search `products/` and `modules/` for the same lines, then fix every copy or name the ones you left.
- **Land your work.** An ordinary pull request needs no go-ahead: open it, queue it and stay with it until it is on `main`, requeueing it if the queue puts it out. Hand it on the same way, never with "wait for the owner's OK" in the brief. Ask first only for a pull request labelled `duet` or `owner-decision`, or when the request says to show the work before it lands.
- **Review the finished change once**, as a whole, and fix what you find before handing it over.

### Load the skill before the first edit

| The work touches | Skill |
| --- | --- |
| What an editor draws or does: `products/*/ui`, `modules/visage-ui` | [hba-plugin-editor](.claude/skills/hba-plugin-editor/SKILL.md); for fingers or an iPad, [hba-touch-editor](.claude/skills/hba-touch-editor/SKILL.md) too |
| `modules/`, a new product, or code that two products share | [hba-shared-platform](.claude/skills/hba-shared-platform/SKILL.md) |
| Factory presets and their macros | [hba-preset-macros](.claude/skills/hba-preset-macros/SKILL.md) |
| A pull request, the merge queue, a CI run | [hba-landing-prs](.claude/skills/hba-landing-prs/SKILL.md) |
| Windows, Linux, RealtimeSanitizer, `desktop-530k0jr`, `sean-ubuntu` | [hba-side-machines](.claude/skills/hba-side-machines/SKILL.md) |
| Demos, films, gallery pictures | [hba-product-media](.claude/skills/hba-product-media/SKILL.md) |

### What a change owes elsewhere

| When you change | Bring along |
| --- | --- |
| A limit, default, count or name | Every place that quotes the old one. `git grep` it across `products/<slug>` (README, `docs/`, help text, tests, session limits), `modules/` and `web/lib` |
| Anything a player can hear or see | The product's unreleased note, `products/<slug>/docs/releases/<version>.md`: correct any line your change makes untrue, and add what is new |
| What a control does, or its help | Its one sentence in `param_help.h`, at most 120 characters, then `python3 factory/manuals/parameters.py <slug>`, which puts it in the manual |
| A product's version | The note that version publishes, `docs/releases/<version>.md`, in the last one's form |
| A C++ line in `products/` or `modules/` | `web/` guides that quote it word for word: `git grep -nF '<the old line>' -- web` |
| Code that runs in `process()` | Plain loops. `std::fill`, `std::max({...})` and other algorithms compile here and fail the Windows build's `[[clang::nonblocking]]` check |
| A rule that reads a file under `web/` | That path in the `sparse-checkout` lists of both the `plan` and the `python` job in `.github/workflows/native.yml`: each runs the rules with no other part of `web/` |

## Commands and the shell

- **Before every commit, `python3 factory/quality/ready.py`.** It formats what you changed and runs Ruff, ty and the repo's rules as CI does, new files included. Commit in a command of its own once you have read `READY`.
- Read a test's own result: in `ctest | tail && git commit` the pipe hides a failure and the commit goes in. After an edit, build before `ctest`: it runs whatever binary is there.
- A `cd` carries into your next command. Give it brackets, `(cd products/diptych && ctest --preset dev)`, and every path here works from the top of the checkout.
- For `\b`, `\s`, `\d` or `\w` use `git grep -P`: with `-E` on a Mac they match nothing, silently. The Mac's own `grep` has no `-P`; its `-E` knows all but `\d`.
- `studio.json` maps slugs to products (`products`, `archive`), so loop over `.items()`; a product's version is in its `CMakeLists.txt`.
- The Mac's `python3` is 3.9 with no packages: `uv run --no-project --with numpy --with scipy python script.py`.
- Start anything longer than a minute in the background and carry on, or end your turn: you are woken when it finishes.
- Wait for a process, or stop one, by its PID or its exact name (`pgrep -x`), over SSH too: `pgrep -f` and `pkill -f` also match the shell that runs them.
- A `.wav` can only be measured (`ffmpeg`, or numpy as above), as neither Claude Code nor Codex can hear one. Say what you measured, and leave judging the sound to the owner's ears.

```bash
# Build and test a product. On a computer others are building on, put the last two in
# python3 ../../factory/quality/build_slot.py -- sh -c '...'
cd products/<product>
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev
ctest --preset dev

# Its engine alone, with no JUCE or Visage: the same three with --preset engine
# Its editor's scripted sessions with Visage's assertions on, at display scales of 1 and 2:
CPM_SOURCE_CACHE="$HOME/.cache/CPM" cmake --workflow --preset assertions

# The shared modules' own tests:
cmake -S modules -B modules/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build modules/build
ctest --test-dir modules/build --output-on-failure

# A scratch program, or one file of the modules' tests, against the shared headers or a product's engine; --check
# compiles it as strictly as CI:
python3 factory/quality/probe.py "$TMPDIR/try.cpp" --product diptych

# compile_commands.json for clangd, from the dev builds configured, or one engine build:
python3 factory/quality/native.py editor --available
python3 factory/quality/native.py editor --preset engine diptych

# The factory's tests, several at a time as CI runs them:
python3 factory/quality/run_tests.py factory/quality
python3 factory/quality/run_tests.py factory/release
```

## Which principles to read

Read each guide that matches the decision before proposing, implementing or reviewing a change. Keep existing-product work focused on the request.

| When the work involves | Read | What to do |
| --- | --- | --- |
| A product idea, major feature, comparison, product claim or change of stage | [Product](docs/PRODUCT.md) | For new products and major features, put the [one-page brief](docs/HBA-Product-Brief.md) in the ticket or design discussion. |
| Voicing, presets, macros, controls, modulation, editor layout, accessibility or input devices | [Design](docs/DESIGN.md) | For interaction changes, run the relevant [playability checks](docs/DESIGN.md#the-playability-test) and report untested devices and hosts. |
| Import, export, saved state, network access, credentials, customer data, dependencies, CI permissions or distribution | [Security](docs/SECURITY.md) | Identify what can be read, written or sent. Check what happens on refusal or interruption. |
| DSP, real-time work, host integration, recall, shared code, performance, tests or build changes | [Engineering](docs/ENGINEERING.md) | Identify the behaviour to preserve and verify it on the affected paths. Separate measurements, listening judgments and untested claims. |

## Repository Structure
- `studio.json`: canonical catalog of studio products, bundle IDs, plugin codes, and release metadata, with the retired products in its `archive`; Python reads it through `factory/catalog.py`.
- `modules/`: the C++ every product shares: `modules/dsp` (real-time DSP), `modules/core` (presets, parameters, the matrix, undo, test probes), `modules/visage-ui` (the editor kit, `hba::kit`) and `modules/plugin-host` (the JUCE side). **[Its map](modules/AGENTS.md) names every class, helper and test probe: search it before you write one.**
- `cmake/`: the build every product shares, its presets, patches and test budget ([its map](cmake/AGENTS.md)).
- `products/`:
  - `tract-form` — Polyphonic formant synthesizer with eight voiced and eight noise operators, sidechain capture and a 16-step sequencer (JUCE 9 + Visage 1.0)
  - `pole-field` — 14-pole Z-plane morphing filterbank (JUCE 9 + Visage 1.0)
  - `cutline` — Eight-lane drum machine & sequencer whose grid is what plays: five drum engines per lane through a kit bus, PLAY performance pad & MIDI slicer (JUCE 9 + Visage 1.0)
  - `torus-glide` — Bar-locked Shepard-Risset & polyphonic chord-bend pitch-manifold synth with five independent MPE paths (JUCE 9 + Visage 1.0)
  - `strike-body` — Phase-locked neuro snare, clap, rim, tom & nonlinear modal percussion synthesizer; kicks are Kick Stencil's (JUCE 9 + Visage 1.0)
  - `livecut-redux` — Breakbeat & spectral live slicer (JUCE 9 + Visage 1.0)
  - `kick-stencil` — Kick synthesizer with transient import and sidechain alignment (JUCE 9 + Visage 1.0)
  - `subprint` — Reese synthesizer with stereo print generation and stacking (JUCE 9 + Visage 1.0)
  - `prism-vein` — Chord resonator & spectral colour FX: Lattice, Comb, Vocoder & Freeze engines over a mono sub, with Bark auto-tame and per-string MPE (JUCE 9 + Visage 1.0)
  - `hba-2x9` — Dual-filter saw-stack & wavetable polyphonic synthesizer with inter-filter ADAA2 saturation (JUCE 9 + Visage 1.0)
  - `resolvent` — Phase-locked partial mover: every partial glides into the harmony you choose, with per-finger MPE targets and echoes that resolve into it (JUCE 9 + Visage 1.0)
  - `backplane` — Phase-coherent 3-way STN & multiband modular FX workstation with drawable Poly-ADAA2 LUTs (JUCE 9 + Visage 1.0)
  - `phase-weld` — Cross-track acoustic force-field stereo FX with 24-band Bark carving, stereo-azimuth spectral parting, 0° kick-sub phase lock & lock-free Peer Field Bus
  - `diptych` — Dual filter: any two of the shared filter models in series, parallel, left/right or mid/side, with the modulation matrix (JUCE 9 + Visage 1.0)
  - `drive-braid` — Three-band distortion with independent pair and three-way interactions, in development (JUCE 9 + Visage 1.0)
  - `skewline` — Giant-FFT group delay and phase scaling with a protected bass range, in development (JUCE 9 + Visage 1.0)
  - `lumenverb` — Reverb: a Dark Velvet Noise chamber (decay through gate to reverse swell) crossfaded with an eight-line Kronecker FDN with shimmer and freeze (JUCE 9 + Visage 1.0)
  - `sendust` — Tape echo: a Jiles–Atherton hysteresis WDF tape head over a four-head delay with wow, flutter and Kronecker dub feedback, or as a tape bus (JUCE 9 + Visage 1.0)
  - `peak-mantle` — Loudness chain: dispersive allpass chirp, 3-band OTT, 24-band Bark masking clipper and 4x oversampled limiter, in Precision or zero-latency Direct mode (JUCE 9 + Visage 1.0)
  - `hitglide` — Closed-loop ballistic rhythm-to-pitch continuum instrument and break-to-tone FX (JUCE 9 + Visage 1.0)
  - `hba-g96` — 2D Voronoi timbre-terrain granular and extrema-locked polyphonic synthesizer (JUCE 9 + Visage 1.0)
  - `nitride` — Polyphonic wavetable, thru-zero linear FM, and dual nonlinear-filter synthesizer (JUCE 9 + Visage 1.0)
  - `hba-3x12` — Twelve-voice additive synthesizer with three bar-synchronised harmonic clocks (JUCE 9 + Visage 1.0)
  - `isotidal` — Twelve-voice spectral synthesizer with 512 bandwidth-enhanced partials, viscous advection and WAV or PNG resynthesis (JUCE 9 + Visage 1.0)
  - `orbit-tension` — 4-node cross-feedback modulation, nonlinear resonance & live audio-morphing space FX with Orbital Morph Arena, Passive Energy Tank & LR4 Sub Shield (JUCE 9 + Visage 1.0)
  - `kymogram` — Twelve-voice sampler synthesizer: Classic, Granular, Additive and Spectral, loop-window, Wavescan and slice playback of 24 sources or the player's own sample through a clocked, quantised vintage converter and a morphing z-plane filter (JUCE 9 + Visage 1.0)
  - `vitrelith` — 12-voice polyphonic physical-modeling, VPM & formant-exciter synthesizer with Dispersive Waveguides, 16-mode Coupled Chladni Modal Body, 3-band Formant Skirt & 4-lane Free EG (JUCE 9 + Visage 1.0)
  - `varactor` — 12-voice West Coast complex-oscillator, ADAA2 wavefolder, nonlinear CdS vactrol low-pass gate, diode-acid filter & 32-step polymetric parameter-lock sequencer / arpeggiator synthesizer (JUCE 9 + Visage 1.0)
  - `hatflux` — 8-voice MPE physical & analog hi-hat, cymbal, granular shaker & 4-lane polymetric micro-groove top-loop synthesizer (JUCE 9 + Visage 1.0)
  - `kindred` — Nine-pad MPE sample instrument on a 48 kHz timbre map of the player's own sounds, with four pad engines, a step pattern and factory kits as recipes drawn from the map (JUCE 9 + Visage 1.0)
  - `stage` — Visuals played by a track, in development: notes choose scenes, and the sound, MIDI and Motion play eight controls each scene names. Its companion Stage Sound (`sound/`) sends the mix, and the Stage Screen (`app/`, Electron) draws the scenes and has Claude write them (JUCE 9 + Visage 1.0)
  - `wakefield` — GPU-compute 2D nonlinear wavefield continuum, Mach-wake automation synthesizer and moving-clamp acoustic FX across Metal, Direct3D 11, Vulkan and CPU fallback, in development (JUCE 9 + Visage 1.0)
  - `timeslip` — Multiband elastic and tape time-shaper, coupled fader gate, stereo time-slip and 12-slot live performance instrument, in development (JUCE 9 + Visage 1.0)
  - `apside` — Twelve-voice polyphonic 4D pitch-locked driven limit-cycle synthesizer with real-time neural Jawari curved-bridge unilateral-contact filter, in development (JUCE 9 + Visage 1.0)
  - `afterbar` — Experimental audio-to-MIDI transcription and composition tool (JUCE 9)
- `factory/`:
  - `factory/release/live_layouts.py` builds the optional Live VST3 defaults and Racks from the parameter references. See [Host Automation](docs/Host-Automation.md).
  - Python release packaging (`factory/release/`: VST3, AU, CLAP and the app; the pinned `pluginval.sh` and `clap-validator.sh` that CI and releases run; `linux-install.sh`, the `install.sh` of the Ubuntu archives, which installs for the user and uninstalls only what it installed; `payloads.py`, which keeps the plug-ins an All Plugins bundle built for the next one)
  - verification (`verify_product.py`, `verify_recall.py`)
  - CI/quality tooling (`factory/quality/`)
  - the merge queue's status and alarm (`factory/release/queue_status.py`, which `.github/workflows/queue-watch.yml` runs after every Studio checks run, every push to main and on a timer, and which also starts main's two-hourly build, the bundle's nightly check and Store watch)
  - offline audio demo renderer (`factory/showcase/`)
  - the parameter references' regenerator (`factory/manuals/parameters.py`)
  - what every product's `tools/assign_macros.py` shares (`factory/macros_lib.py`: the `--check`/`--rewrite` command line, reading and writing the presets byte for byte, the rules every preset's eight macros keep, and the route builders; the script keeps its own macro table or design code, destinations and slot count)
- `research/`: offline studies (the gain study drives the Livecut Redux and Tract Form engines; CI compiles it in the factory job), the redesign study of Ligature, a retired product, and `research/performance/`, the VST3 playback benchmark (`run.py`, `report.py`).
- `film/`: the studio's videos in Remotion, and the takes, footage, narration and mixes they are made from (`film/README.md`).
- `design/`: the studio mark and installer artwork (`design/studio/render-installers.sh`).
- `docs/`: CI timing and audit trackers (`ci-audit-2026-11-30.md`, `native-pr-timing.md`), and `docs/architecture.html`, the measured map of the modules, what each product shares and what it still writes for itself (open it in a browser; its numbers live in one `ARCHITECTURE` object). It was measured on 2026-12-12 over 26 products: Afterbar, Varactor, Hatflux and Kindred came later, and its counts are of that day.
  - `docs/state-machines.md`: what in the plug-ins, the shared modules, Stage, the website and the release tooling moves between states, what must always hold, the bad states the code could reach and the tests that hold each fix. A change to a machine in it changes its table in the same pull request.
  - `docs/DEVELOPMENT.md`: machine setup, builds, checks, the website and what a pull request goes through. `README.md` is the front page for musicians, so build and test notes go here.
  - [Studio principles](#which-principles-to-read) and the [listening test](docs/PRODUCT.md#hear-the-difference-at-the-source) with its settings and comparison passages.
- `.claude/skills/`: the studio's agent skills (`hba-plugin-editor`, `hba-preset-macros`, `hba-product-media`, `hba-shared-platform` for building on or consolidating into `modules/`, `hba-landing-prs` for taking a PR through the merge queue, `hba-side-machines` for building and testing on the founder's Windows and Ubuntu machines before CI, `hba-touch-editor` for how an editor answers fingers on an iPad).
- `web/`: Next.js + React website (`https://humanbeingaudio.com`): plain TypeScript in `lib/`, the server's Effect programs, config and vendor services in `server/`, pages and routes in `app/` (`web/AGENTS.md`). `npm test` there reads `studio.json`, `products/*/presets`, `products/*/docs/parameters.json` (each plug-in's manual at `/plugins/<slug>/manual`), the C++ lines its guides quote, and `factory/release`, so product changes can break it. In a new worktree, `npm ci` first.

## A product's stage
A product's optional `stage` in `studio.json` decides what builds, releases, sells and shows it:

| Stage | CI | Release | Store | Website |
|---|---|---|---|---|
| `development` | built and tested | refused | no | nothing |
| `experiment` (always `tier: free`) | built and tested | free, on GitHub | no | an unlisted `/lab` page |
| none: released | built and tested | yes | when `tier: paid` | its page, manual and changelog |
| in `archive`: retired | its code is gone | no; its final release is given away | archived by hand | `/archive` |

The website and Store watch read `PAID_PRODUCTS_LISTED` in `web/lib/listing.ts` to decide whether to offer paid products. A retired product's slug, name, bundle ID and plug-in codes, its companions' included, are never used again. The four runbooks (add in development, open an experiment, release, retire) are in `factory/release/README.md`, "A product's stage".

## Real-Time Audio Safety & Compiler Rules
- Every engine `process()` path MUST be zero-allocation, lock-free, syscall-free, and pass Clang `-Wfunction-effects -Werror=function-effects` (`[[clang::nonblocking]]`) plus RealtimeSanitizer (`cmake --workflow --preset rtsan`, Linux only).
- RealtimeSanitizer runs every engine test. A slow one samples its sweeps there with `hba/core/test/sweep.h`; none is compiled out under `HBA_RTSAN`, and `hba_realtime_suite` leaves out only the tests that read a clock (`"~[timing]"`) and Livecut Redux's two tags that play no engine. It watches every marked function, not only an engine's entry points: tests call hundreds of them directly. To make it cheaper, change `cmake/realtime`, never what is marked.
- Every product's `hba_program_tests` (`modules/plugin-host/tests/RenderTests.cpp`):
  - plays every program at 44.1, 96 and 192 kHz in blocks of 0, 1, 7 and 333 samples, through its bypass too, with a rolling transport and a SysEx longer than a plug-in reserves. On Linux each block plays from a nonblocking function under RealtimeSanitizer (`hba_realtime_probe`, `cmake/StudioHelpers.cmake`), so `processBlock`, `processBlockBypassed` and every shared piece under them are checked as the plug-in ships.
  - holds a key and the pedal through a bypass, through a host's reset and through a new prepare: none may leave a note sounding, a pedal down or a wheel moved, and an instrument is silent while bypassed, its sidechain fed.
- Only pull requests can request `HBA_TEST_DEPTH=quick`. The queue runs at full depth, with the same RealtimeSanitizer sampling described above, and so does main's build when it tests (it only refreshes its caches once the queue has passed its range). `HBA_TEST_DEPTH=quick ctest --preset engine` runs the quick depth locally.
- Processor owns Undo/Redo & A/B `hba::core::History` so history persists across closing/reopening the editor.

## Rules are tests
- The repo's rules are the tests in `factory/quality/test_repo_rules.py`; `ready.py` runs them.
- When an agent is corrected, the fix is a check (a rule there, a `static_assert` or a product test) whose failure message says what to do. Guides and skills hold only what can't be checked.
- A new regression test has to fail without the fix. Take the fix out, watch the test fail, then put it back.
- Comments say why, only where the code can't. No narration, no history.
- This file, the skills and `.claude/settings.json` are tested too: [`factory/agent-evals`](factory/agent-evals/README.md) replays the mistakes agents have made here. Run the cases your change touches, before and after it.
- Plans, specs and audits go on the HBA ticket and in the PR description; a working copy can sit in the session's scratch folder.

For a prevention pass, use the skill matching the task under `.claude/skills/`:

- [hba-prevent-regressions](.claude/skills/hba-prevent-regressions/SKILL.md) traces fixes and review threads to a constraint and proves it on the old code.
- [hba-no-comments](.claude/skills/hba-no-comments/SKILL.md) turns comment promises into checks and keeps essential rationale.
- [hba-formal-verification](.claude/skills/hba-formal-verification/SKILL.md) replays ordering failures against a bounded model and the implementation.
- [hba-test-contracts](.claude/skills/hba-test-contracts/SKILL.md) checks what a replacement test protects before an old assertion goes.

## Merge queue
- A pull request is its author's until it is on `main`. `python3 factory/release/queue_status.py` shows the queue and ends with the verdict and what to do next.
- An open `Merge queue: main is red`, `stalled` or `failing` issue means main or the queue needs someone now; Queue watch closes it when main is green and the queue moves again.
- Cancelling or re-running another agent's run is the owner's call.
