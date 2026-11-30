# Tract Form — design (2.0)

Tract Form is a monophonic bass synthesizer for neurofunk drum & bass. One master
sine drives everything: it phase-modulates two reese voices, and it also becomes
a clean, mono, phase-locked sub that bypasses all processing.

Approved 2026-11-15 for beta 0.1; this revision describes 2.0 as shipped. This
file is the contract between the engine, the plugin shell and the interface.
Change it in the same commit as the code it describes. Numbers here come from
`core/include/tf/params.h`, `core/include/tf/feel.h` and the engine; where they
disagree, the code is right and this file is the bug.

## Decisions

| Area | Choice | Reason |
|---|---|---|
| Shell | JUCE 9 | Canonical VST3/AU/Standalone, parameters, state. |
| Interface | Visage 1.0 (Metal, Direct3D, Vulkan) | GPU vector rendering, headless screenshots. |
| Engine | Plain C++20, no JUCE | Fast tests, portable. |
| Licence | AGPL-3.0-or-later | Matches JUCE's open-source terms. |
| Formats | VST3 and Standalone; Audio Unit on macOS | Ableton Live 12 hosts VST3 and AU, not CLAP. |
| Platform | macOS 12+ (universal), Windows x64, Ubuntu 26.04 x86_64 | |
| Voices | Monophonic, last-note priority, Mono or Legato | Phase relationships stay deterministic. |
| Build | CMake presets, CPM, shared `cmake/` studio helpers | One command, pinned tags, no submodules. |
| Tests | Catch2 v3, pluginval, auval | Empirical checks over review rounds. |

Company `Human Being Audio`, bundle id `com.humanbeingmusic.tractform`,
manufacturer code `Hbmu`, plugin code `Trfm`.

## Modules

```
core/     tf_core    Parameter table, Params struct, lanes, vowels, preset JSON. No JUCE, no Visage.
engine/   tf_engine  All DSP. Depends on tf_core, hba_dsp and HIIR only.
ui/       tf_ui      Visage frames. Depends on tf_core. Talks to the ui::Model interface.
plugin/   TractForm  JUCE shell: formats, APVTS, MIDI, state, presets, analysis, history.
tools/    tf-render  CLI: preset + note + bars -> WAV, with measurements. Engine only.
tests/               Catch2: core, engine, ui editing, plugin.
presets/             Factory presets, one JSON file each.
brand/, press/       Generated identity and press pack.
```

Dependency direction is one way: `plugin -> ui, engine -> core`. `ui` and
`engine` never include each other or JUCE. Shared studio code comes from
`modules/` (`hba_dsp`, `hba_core`, `hba_plugin_host`, `hba_visage_ui`,
`hba_studio_ui`).

## Signal flow

Oversampled domain. `M` is `quality` (2×, 4× or 8×) live and 16× for Bounce WAV,
halved at 88.2 kHz and above and quartered at 176.4 kHz and above, never below 2×.
Control values are recomputed every 16 oversampled samples and ramp linearly in
between; parameters are one-pole smoothed (10 ms) at that rate.

1. **Pitch**: `f0` is the note (after glide) plus `octave` (−2 … +1 octaves),
   pitch bend and Punch, in semitones.
2. **Master sine** at `f0`.
3. **Sub source**: the master's phase rotated by Fit plus the phase the sub's LR4
   low-pass takes away at `f0`, so at `fit` 0 the sub at the output is in phase
   with the master. **Sub warmth** `s` adds phase-locked 2nd and 3rd harmonics
   before that low-pass: `(sin p + h2 sin 2p + h3 sin 3p) / (1 + h2)`,
   `h2 = 0.24 s + 0.14 s²`, `h3 = 0.14 s + 0.08 s²`.
4. **Reese A, B**: each plays its model (Sine, Saw, Pulse, PD; "Revision 2, pass 1")
   stacked `stack` deep, phase-modulated by the master with index
   `I_v = pm_v · coupling · 8 rad` and by the feedback. Frequencies
   `f0 · ratio_v · 2^(detune_v · beat / 1200)`, or under Beat lock a constant offset
   in Hz. Phase offsets `aPhase`, `bPhase`.
5. **Feedback**: from undetuned copies of the voices, a delay of `fbTime` cycles of
   the note with taps at n and 2n cycles averaged, read with 3rd-order Lagrange
   interpolation, DC-blocked at 5 Hz, `tanh`, scaled by `fbAmount² · 2π` rad,
   low-passed at `min(reach, 8) · f0`, added to both voices' phase.
6. **Filter, Pre position**: the filter at `reach · f0` ("Revision 2, pass 1").
7. **Tract, Pre position** (`tractPos`, default): per voice, five parallel
   trapezoidal SVF band-passes with alternating sign, interpolated in the log
   domain between `vowelA` and `vowelB` at `morph`. `tractShift` moves every
   formant by ±24 semitones with its bandwidth, so Q holds under shift; `tractQ`
   scales the bandwidths from 2.38× (0) through the vowel's own (0.5) to 0.42× (1),
   trimming the level by −3 dB × (`tractQ` − 0.5). Output `(1−t)·x + t·comp·Σ`,
   `t = tract`, `comp` a per-vowel loudness constant.
8. **Fold**, per voice at 16× (reduced like `M` at high host rates): `x' = g·x + 0.5·asym`, `g = 10^(drive·30/20)`,
   through `hba::dsp::MultiShaperAdaa2` (second-order antiderivative
   anti-aliasing) with one of five shapers, `foldType`: Fold (triangle), Sine,
   Tube, Buchla, Clip. DC blocker at 10 Hz. Output `(1−w)·x + w·f(x')`,
   `w = warp`. A type change crossfades over 10 ms.
9. **Tract, Post position**: the same tract after the fold. Moving `tractPos`
   crossfades.
10. **Filter, Post position** (`filterPos`, default). In the Pre position a Clean
    low-pass four times above Reach bounds the fold's harmonics here instead.
11. **Weight** ("Revision 0.2").
12. **Sculpt**, `sculptMode`: Bell (the pitch-tracked bell bank of "Revision 0.2"),
    Phaser (the bands as all-passes, fed back by `sculptRes`, mixed by
    `sculptDepth`) or Comb (a damped feedback comb tuned to `sculpt · f0`).
    With Width above 0, Phaser and Comb detune the channels apart by up to
    ±0.035 octave. A mode change crossfades over 10 ms.
13. **Width**: `b = 1 − 0.82·w`, `L = (A + b·B) / (1 + b)`, `R = (B + b·A) / (1 + b)`.
    At `w = 0` both channels carry the same sum; at `w = 1` each keeps 18% of the
    other voice, so the reese still beats in headphones.
14. **Decimate** by `M` with polyphase IIR half-bands (HIIR). The sub source
    passes an identical decimator, so the two paths are sample-aligned by
    construction.

Base rate. The split is `subSplit · f0`, held to 30–400 Hz.

15. **Growl path**: LR4 high-pass at the split, then **Squash** (three bands
    split at 200 Hz and 2.5 kHz, upward and downward compression, make-up that
    never lowers the level), times a fixed 2.4.
16. **Mid/side**: side high-passed with LR4 at `xover`, the mid through the
    matching all-pass; `midGain`, `sideGain`.
17. **Growl ceiling**: the sub is a sine, so its peak is known exactly every
    control period. The growl gets what is left, `G = ceiling · 0.96605 − subPeak`
    (never under −60 dBFS). At 4×, a soft clipper towards 0.85 G per channel
    (first-order ADAA), then a linked trim at 0.73 G, each followed by a
    4th-order Butterworth high-pass at 1.1 × the split on both channels (together
    an LR8) to remove the low frequencies clipping regenerates; then a look-ahead
    true-peak limiter on the growl alone, threshold G, 120 ms release. Nothing
    here follows the sub's waveform: a gain that moves at the note's rate would
    put growl energy on the fundamental. Then times `growlLevel`.
18. **Sub lock**: the sub source, LR4 low-pass at the split, mono, times
    `subLevel`, through the same 4× trip and delay as the growl and otherwise
    never processed. Its own limiter acts only if the sub alone exceeds the
    ceiling.
19. **Amp**: the ADSR gate times the velocity gain ("Notes and timing") on growl
    and sub alike, then their sum through a linked soft clip to 0 dBFS, its knee at
    the ceiling, as a safety net. With `limit` off the clippers' ceilings relax and
    only that final clip, softened, bounds the output.

How loud the growl can be therefore depends on the room the sub leaves. The two
levels in the Out node are that trade.

Latency reported to the host is the decimator group delay, the clipper's 4× trip
and the limiter's look-ahead: 108 samples at 48 kHz at 2× and 4× (107 at 8×),
102 at 44.1 kHz.

## Notes and timing

- **Note stack**: last-note priority. Releasing the sounding key returns to the
  key held before it as a tie (it glides there over `glide`).
- **Play mode** (`playMode`): **Legato**, the default, ties a note played over a
  held one: it glides there over `glide` and nothing restarts. **Mono** starts
  every note afresh, held keys or not: the amp envelope, Punch and the note clock
  (Retrig, 1-Shot and Free R lanes) restart, and with Phase reset the phases
  reset after the 1 ms fade.
- **Portamento** (`glideMode`): **Legato**, the default, glides only between
  tied notes; any other note starts at pitch. **Always** also glides into a
  new note from the last pitch played.
- **Phase reset** (`phaseReset`, on): a note that is not tied resets master, A, B
  and the stacks' side voices (to a fixed spread of phases). If the gate is still
  open it fades out over 1 ms first, as a raised cosine so the fade adds no
  splatter of its own; then the note begins.
- **Amp envelope**: exponential ADSR. Attack 1–500 ms (an RC charge that reaches
  full level at the attack time), Decay 10–2000 ms to Sustain (0–1), Release
  5–2000 ms reaching exact zero at the release time; the engine then goes idle
  and writes exact silence.
- **Punch**: at each note start the pitch jumps `punchAmt` (0–24 st) times
  `0.4 + 0.6 · velocity` and decays exponentially to 1% over `punchMs`.
- **Velocity**, scaled by `velSens`: amp gain `1 + 0.6 · velSens · (v − 1)` (at
  least 0.15), Drive `+ 0.25 · velSens · (v − 1)`, Reach `× 2^(1.5 · velSens · (v − 1))`.
  At velocity 1 nothing changes.
- **Pitch bend**: ±2, 7, 12, 24 or 48 semitones (`bendRange`); MIDI RPN 0/0 also
  sets it.
- **Expression**, each smoothed: mod wheel (CC1) adds up to 0.35 to Drive; CC74
  offsets Morph by ±0.5; channel aftertouch, or poly aftertouch on the sounding
  note, adds up to 0.35 to Coupling and 0.3 to Sculpt resonance and raises Sculpt
  by up to an octave. CC64 holds notes; CC121 resets the controllers.
- **Movement lanes** ("Movement lanes"): Sync lanes read the host position, lane
  phase `frac(ppq / lengthInQuarters + phase/360)`; when the host is stopped the
  clock runs from note-on at the host tempo. The shapes are defined once, in
  `core/include/tf/lanes.h`; the engine plays them and the interface draws them.

## Parameters

Stable string ids: 109 in all, 64 automatable (Live shows an empty device panel
above 64). The eight macros are the first eight, in knob order. Not automatable:
`punchMs`, `aModel`, `bModel`, `stack`, `spread`, `tractPos`, `filterType`,
`filterPos`, `sculptMode`, `ampAttack`, `ampDecay`, `ampRelease`, `quality`,
`playMode`, `glideMode`, `bendRange`, `octave`, and each lane's Rate, Shape,
Target, Follow, Ratio, Mode and Hz.

| Id | Name | Range | Default |
|---|---|---|---|
| `coupling` | Coupling | 0–1 | 0.72 |
| `beat` | Beat | 0–1 | 0.38 |
| `reach` | Reach | 2–256 harmonics, log | 96 |
| `tract` | Tract | 0–1 | 0.61 |
| `warp` | Warp | 0–1 | 0.46 |
| `sculpt` | Sculpt | ×1.5–×48, log | ×6 |
| `motion` | Motion | 0–1 | 0.78 |
| `width` | Width | 0–1 | 0.64 |
| `glide` | Glide | 0–500 ms, skewed | 12.5 |
| `phaseReset` | Phase reset | off/on | on |
| `beatLock` | Beat lock | off/on | off |
| `punchAmt` | Punch | 0–24 st | 0 |
| `punchMs` | Punch time | 5–180 ms, skewed | 32 |
| `aDetune`, `bDetune` | Detune | −50–50 ct | +19, −19 |
| `aRatio`, `bRatio` | Ratio | 0.25–8, log | 1.000 |
| `aPhase`, `bPhase` | Phase | 0–360° | 0, 180 |
| `aPm`, `bPm` | PM | −1–1 | +0.62, −0.48 |
| `aModel`, `bModel` | Model | Sine, Saw, Pulse, PD | Sine |
| `aShape`, `bShape` | Shape | 0–1 | 0.16 |
| `stack` | Stack | 1–7 | 1 |
| `spread` | Spread | 0–1 | 0.35 |
| `fbTime` | Feedback time | 1/4, 1/2, 1, 2, 4 cycles | 1 cyc |
| `fbAmount` | Feedback | 0–1, squared | 0.49 |
| `vowelA`, `vowelB` | Vowel | a, æ, e, i, o, u | æ, u |
| `morph` | Morph | 0–1 | 0.63 |
| `tractShift` | Shift | −24–24 st | 0 |
| `tractQ` | Tract Q | 0–1 | 0.5 |
| `tractPos` | Tract pos | Pre, Post | Pre |
| `foldType` | Fold type | Fold, Sine, Tube, Buchla, Clip | Fold |
| `drive` | Drive | 0–1 | 0.42 |
| `asym` | Asym | 0–1 | 0.18 |
| `weight` | Weight | 0–1 | 0.3 |
| `filterType` | Filter | Clean, Ladder, MS-20, Low-pass, Notch | Clean |
| `filterRes` | Resonance | 0–1 | 0.25 |
| `filterDrive` | Filter drive | 0–1 (0–24 dB) | 0 |
| `filterPos` | Filter pos | Pre, Post | Post |
| `sculptDepth` | Sculpt depth | −1–1 | −0.5 |
| `sculptCount` | Sculpt bands | 1–6 | 3 |
| `sculptSpread` | Sculpt spread | 1.2–4, log | 2 |
| `sculptRes` | Sculpt resonance | 0–1 | 0.5 |
| `sculptMode` | Sculpt mode | Bell, Phaser, Comb | Bell |
| `midGain` | Mid | −12–12 dB | 0 |
| `sideGain` | Side | −12–12 dB | +4.2 |
| `xover` | Crossover | 60–300 Hz, log | 100 |
| `velSens` | Vel sens | 0–1 | 0.35 |
| `subSplit` | Sub split | ×1.5–×6, log | ×2.75 |
| `fit` | Fit | 0–360° | 0 |
| `subWarmth` | Sub warmth | 0–1 | 0.22 |
| `subLevel` | Sub | 0–1 | 0.5 |
| `growlLevel` | Growl | 0–1 | 1 |
| `squash` | Squash | 0–1 | 0.3 |
| `ampAttack` | Attack | 1–500 ms, skewed | 2 |
| `ampDecay` | Decay | 10–2000 ms, skewed | 180 |
| `ampSustain` | Sustain | 0–1 | 1 |
| `ampRelease` | Release | 5–2000 ms, skewed | 30 |
| `limit` | Limit | off/on | on |
| `ceiling` | Ceiling | −12–0 dB | −0.3 |
| `quality` | Quality | 2×, 4×, 8× | 4× |
| `lane{1..4}On` | Lane | off/on | on |
| `lane{1..4}Rate` | Rate | 8 bars … 1/32, below | 1/8, 1/4, 1/8, 1/2 |
| `lane{1..4}Phase` | Phase | 0–360° | 0, 90, 180, 270 |
| `lane{1..4}Depth` | Depth | −1–1 | 0.62, 0.79, 0.46, 0.38 |
| `lane{1..4}Shape` | Shape | Sine, Triangle, Ramp up, Ramp down, Square, Steps, Custom | Sine |
| `lane{1..4}Target` | Target | the thirteen targets below | Phase, Morph, Drive, Beat |
| `lane{1..4}Follow` | Follow | Own, Lane 1–4 | Own |
| `lane{1..4}Ratio` | Ratio | ÷4, ÷3, ÷2, ×1, ×2, ×3, ×4 | ×1 |
| `lane{1..4}Mode` | Mode | Sync, Retrig, 1-Shot, Free, Free R | Sync |
| `lane{1..4}Hz` | Hz | 0.05–20 Hz, log | 0.5 |
| `playMode` | Play mode | Mono, Legato | Legato |
| `glideMode` | Portamento | Always, Legato | Legato |
| `bendRange` | Bend range | ±2, 7, 12, 24, 48 st | ±2 |
| `octave` | Octave | −2, −1, 0, +1 oct | 0 |

`quality` is a machine setting: presets do not restore it and undo does not
record it.

## Movement lanes

Rates: 8 bars, 4 bars, 2 bars, 1 bar, 1/2, 1/4, 1/4T, 1/8, 1/8T, 1/16, 1/16T,
1/32. `Steps` holds eight values per cycle from a fixed hash of the lane and step
index, so each lane has its own pattern and it repeats identically on every pass.

Modes: **Sync** runs on the host position; **Retrig** on a clock restarted at
each new note; **1-Shot** plays one cycle from the note start (Phase sets where
it starts) and holds its end; **Free** runs at `lane{n}Hz` on its own running
clock, free of tempo and transport; **Free R** is Free restarted at each new note. A lane
following a Free or Free R lane runs on its leader's clock at the ratio.

Every lane is scaled by `depth` and `motion`, and lanes aimed at the same target
add. Moved values are clamped to the parameter's range; Phase and Fit wrap.

| Target | Full depth moves it by |
|---|---|
| Phase | ±90° on the two voices, opposite ways; wraps |
| Morph, Drive, Beat, Coupling, Weight, Width | ±0.5 |
| Reach, Sculpt | ±2 octaves (they are harmonic numbers, so they move by ratio) |
| Fit | ±180°; wraps |
| Shift | ±18 st |
| Shape (both voices), Res (filter resonance) | ±0.5 |

Following, drawn curves and editing are as in "Revision 0.2". The engine reads
each lane's settings once per control tick and plays it with the same
`hba::dsp` lane functions the interface draws with.

## Vowels

Frequencies in Hz, gains in dB, bandwidths in Hz. a/e/i/o/u are the bass voice
from the Csound manual's formant appendix. æ uses Peterson & Barney male means
for F1–F3; its upper formants, gains and bandwidths are estimates to be tuned by
ear.

| Vowel | F1–F5 | Gain | Bandwidth |
|---|---|---|---|
| a | 600 1040 2250 2450 2750 | 0 −7 −9 −9 −20 | 60 70 110 120 130 |
| æ | 660 1720 2410 3300 3750 | 0 −8 −14 −20 −28 | 70 90 110 130 140 |
| e | 400 1620 2400 2800 3100 | 0 −12 −9 −12 −18 | 40 80 100 120 120 |
| i | 250 1750 2600 3050 3340 | 0 −30 −16 −22 −28 | 60 90 100 120 120 |
| o | 400 750 2400 2600 2900 | 0 −11 −21 −20 −40 | 40 80 100 120 120 |
| u | 350 600 2400 2675 2950 | 0 −20 −32 −28 −36 | 40 80 100 120 120 |

## Interface

One screen, no tabs, resizable with a fixed aspect ratio. Default 1280×762
logical pixels, minimum 960×572.

- **Top bar**: the product wordmark (opens the studio About page), preset name
  with previous/next and Save, Undo, Redo, the A/B slot, and the eight macro
  knobs with live modulation arcs. The preset menu offers categorized presets,
  Save User Preset and A/B copy; Shift+Enter on A/B also copies the active slot.
- **Signal graph**, seven columns: Master, Reese A/B, Tract, Fold, Filter, Sculpt,
  Out ("Revision 2, pass 1"), with the sub path (Split, Fit, Warmth) underneath
  from Master to Out. Each node draws its own live shape and holds its own values.
- **Analysis**: scope (master, growl, output, phase-locked to the master), phase
  correlation, spectrum.
- **Movement**: four lanes (on, target, follow, rate or Hz, mode, phase, shape,
  depth) drawn with a moving playhead; the selected lane's curve is edited in
  place.
- **Output**: meters, Attack, Decay, Sustain, Release, Squash, Limit, Ceiling and
  Bounce WAV.
- **Voice bar**: Mode (`playMode`), Glide, Portamento (`glideMode`), Bend,
  Octave and Quality.

No taglines, legends or helper text. Everything is drawn as vectors; no bitmaps.

`ui` reads and writes through `ui::Model`: real-valued get/set with gesture
begin and end (`beginNudge` for a mouse-wheel or arrow-key step, so a burst on
one control is one undo step), lane curves (`setCustomLaneCurve` writes a curve
and switches its lane to Custom as one undo step), preset operations, history,
offline WAV rendering, and a `Visuals` snapshot (scope, stereo field, spectrum,
levels, gain reduction, lane state, current note, the macros as moved). The
plugin publishes the engine's per-block status whole
(`hba::host::TelemetryChannel`), so the interface never pairs one block's gate
with another block's note. `FakeModel` drives headless rendering.

**History**: the processor owns undo/redo (64 steps per A/B slot) and A/B, so
they survive closing the editor. A parameter gesture, preset change or A/B copy
is one step; curve drags and nudge bursts coalesce within 450 ms. Restoring a
session clears both.

## Bounce WAV

Renders the current patch offline at 16× for exactly four bars at the host tempo
and the last played note, writes 32-bit float WAV to
`~/Music/Human Being Audio/Tract Form/Resamples/`, and displays Drag WAV when the
file is ready. The button displays Rendering while busy and Retry WAV after a
failed render or write. Any edit supersedes a running render, and closing the
plugin stops it within a block.

## Presets

One flat JSON object per file: parameter id to value in real units, plus `name`
and `category`, and `lane{n}Curve` for each lane that plays a drawn curve.
Missing ids take the default. 54 factory presets are embedded in the binary;
user presets live in `~/Music/Human Being Audio/Tract Form/Presets/`. Categories,
in menu order: Reese, Neuro, Talk, Sub, Motion, Pluck & Stab, then User.

## Verification

Engine properties, each a Catch2 test:

- **Sub stability**: output low-passed at the sub split, 50 ms Hann-weighted RMS
  varies by less than 0.25 dB while all lanes run at full depth, on the default
  and a hot patch at C1, F1 and B1, and on every factory preset.
- **Mono low end**: side energy one octave below `xover` is under −60 dB relative
  to mid. At the crossover itself an LR4 is only 6 dB down.
- **Block independence**: block sizes 1, 7, 64 and 512 give bit-identical output.
- **Ceiling**: 4× true peak never exceeds `ceiling` by more than 0.1 dB.
- **Aliasing**: at 4×, inharmonic energy between 20 Hz and 20 kHz is at least
  70 dB below the harmonics for a 1 kHz note with `drive` and `coupling` at 1 and
  detune at 0. Half-band filters pass some aliases just under Nyquist.
- **Sub independence**: sweeping `growlLevel` from 0 to 1 on a hot patch moves
  the sub band by under 0.05 dB, and the sub band rendered with and without the
  growl agrees to −36 dB (the remainder is linear crossover overlap).
- **Path alignment**: sub and growl paths have equal latency to the sample.
- **Notes**: last-note priority, glide, a note from silence at pitch, Mono
  retriggering an overlapping note where Legato ties it, Phase reset's fade.
- **Fuzz**: random parameters and note streams produce only finite samples.
- **Determinism**: the same input twice gives identical output.
- **Factory presets**: every preset parses, renders finite, and keeps the sub
  stable.

Plugin: a note sounds and decays to silence, landing on its sample inside the
host block; the interface sees the right note, a phase-locked scope and the sub
in the spectrum; state round-trips; every factory preset loads; host parameters
map exactly like the core table; undo and A/B; no audio-callback allocations
(Apple libmalloc instrumentation on macOS).

Compile time: the audio path is `[[clang::nonblocking]]` and built with
`-Wfunction-effects -Werror=function-effects`. The plugin is built with
`JUCE_MODAL_LOOPS_PERMITTED=0`, tests included.

Hosts: pluginval at strictness 10, `auval -v aumu Trfm Hbmu`.

Interface: `tf-ui-snapshot` renders the editor headlessly against `FakeModel`;
`tf-plugin-snapshot` plays a note through the real processor and renders the
interface from the real analysis, with no host or audio device.

## Revision 0.2

The sections from here on record how the design got to 2.0. Where they differ from
the sections above, the sections above describe the shipped product.

Listening to 0.1 showed the Neuro presets were close to white noise: with the
lanes off, Chrome Rasp had −17 dB of its mid-range energy off the note's
harmonics and a flat spectrum, against −53 dB and −3.8 dB per octave with
feedback off. Three causes: the feedback delay was timed to the beat rather than
the pitch; detuned voices shared one folder; and nothing limited how many
harmonics distortion made.

The rule for 0.2: **everything that adds spectrum is locked to the master, and
the growl's harmonics are bounded and weighted to the bottom.**

### Harmonic core

- **Per-voice distortion.** Reese A and Reese B each run through their own tract
  and fold. `width` mixes them afterwards, so detuned voices never intermodulate
  in a shared nonlinearity. (0.2 mixed with `L = (A + (1−w)·B) / (2−w)`; 2.0 keeps
  18% of the other voice at full width, see "Signal flow".)
- **Reach** (`reach`, 2–256, a harmonic number, default 96): a 24 dB per octave
  low-pass at `reach · f0` after the fold. It follows pitch, glide and bend. It is
  a ceiling to pull down, not a wall: at the default it sits near 4 kHz on F1.
- **Weight** (`weight`, default 0.3): extra slope, from 0 to −12 dB per octave
  (`feel::weightSlopeDb`), by blending in one and then two one-pole low-passes.
  The pivot is `max(3, 1.5 · subSplit) · f0` and the octave above it keeps its
  level, so Weight leans the spectrum without lowering it. The fold is already
  bottom-weighted (about −14 dB per octave at default drive), so a little goes a
  long way.
- **Fit** (`fit`, 0–360°): rotates the sub against the growl. At 0 the sub at
  the output is in phase with the master, with the sub low-pass's phase at `f0`
  compensated; `fit` adds to that. It changes how the two waveforms interleave,
  which shows as the crest factor of the sum.
- **Feedback in cycles.** `fbTime` is `1/4 cyc` … `4 cyc`: a delay of that many
  cycles of the note, so the loop is a comb on the harmonics. The beat-timed
  delays of 0.1 are gone: a delay unrelated to the pitch is what turned the loop
  chaotic. The loop is fed from undetuned copies of the voices, averages the taps
  at n and 2n cycles, and is low-passed at `min(reach, 8) · f0`, so it thickens
  the low harmonics and cannot bring noise back as Reach opens.
- **Beat lock** (`beatLock`): the Beat macro then selects a division
  (`choices::beatLock`, via `feel::beatLockIndex`) and the two voices are offset
  by a constant frequency so their fundamentals beat exactly once per division.
  Each voice keeps its share of the offset in proportion to its Detune setting,
  with its sign.

There are eight macros, in signal order: Coupling, Beat, Reach, Tract, Warp,
Sculpt, Motion, Width. They are the first eight parameters the plugin exposes,
in that order, so a controller's first bank is the macro row.

### Measuring noise

`tf-render --metrics` adds `tiltDbPerOct` (octave bands from 500 Hz up to
`0.8 · reach · f0`, so the Reach cut-off is not counted as tilt) and
`offHarmonicDb` (the share of 300 Hz–6 kHz energy further than a tolerance
from any harmonic of the note; white noise reads about −1 dB). Presets are held
to targets with the lanes off:

| Category | Tilt, dB per octave | Off-harmonic |
|---|---|---|
| Reese | −14 to −7 | under −30 dB |
| Neuro | −9 to −4 | under −25 dB |
| Talk, Motion | −10 to −5 | under −25 dB |

### Sculpt

Movement by subtraction: a bank of `sculptCount` (1–6) bell filters after Reach
and Weight, per channel, at the oversampled rate. Band `i` sits at harmonic
`sculpt · sculptSpread^i` of the note, so the bank tracks pitch, glide and bend;
bands above 0.45 of the sample rate are skipped. `sculptDepth` sets every band's
gain (`feel::sculptGainDb`: negative cuts notches down to −30 dB, positive lifts
peaks up to +15 dB, zero bypasses the stage) and `sculptRes` their width
(`feel::sculptQ`). Sweeping `sculpt`, the macro, moves the whole bank.

| Id | Name | Range | Default |
|---|---|---|---|
| `sculpt` | Sculpt | ×1.5–×48, log | ×6 |
| `sculptDepth` | Sculpt depth | −1–1 | −0.5 |
| `sculptCount` | Sculpt bands | 1–6 | 3 |
| `sculptSpread` | Sculpt spread | 1.2–4, log | 2 |
| `sculptRes` | Sculpt resonance | 0–1 | 0.5 |

### Movement

The four lanes keep their timing rule (phase from the host position) and gain
three things.

**Targets.** A lane moves one of ten parameters, chosen by `lane{n}Target`
(2.0 adds Shift, Shape and Res; the full table is under "Movement lanes"):

| Target | Full depth moves it by |
|---|---|
| Phase | ±90° on the two voices, opposite ways; wraps |
| Morph, Drive, Beat, Coupling, Weight, Width | ±0.5 |
| Reach, Sculpt | ±2 octaves (they are harmonic numbers, so they move by ratio) |
| Fit | ±180°; wraps |

Lanes aimed at the same target add. The defaults are the four fixed lanes of 0.1.

**Following.** With `lane{n}Follow` set to another lane, this lane plays that
lane's shape or curve at `lane{n}Ratio` (÷4 … ×4) times its rate, with its own
phase, depth and target. One drawn gesture can then drive several parameters in
step, out of step or inverted. Chains resolve to their end; a loop falls back to
the lane's own shape.

**Drawn curves.** With `lane{n}Shape` set to Custom the lane plays its `Curve`:
up to 32 breakpoints over one cycle, each leaving by a line (bent by a tension),
a smooth half-cosine or a hold. The built-in shapes are also the starting curves:
editing a Sine lane converts it to the two-point curve that is exactly a sine.
Curves are not host parameters. They live in the session state, travel in a
preset as `lane{n}Curve` when the lane plays them, and reach the audio thread as
a plain copy.

Only a lane's on switch, phase and depth are automatable; the rest shapes the
lane rather than performs it. That left 54 automatable parameters in 0.2.

`core/include/tf/lanes.h` holds all of this once: the engine plays a lane with
`laneSend` and the interface draws it with the same call.

**Editing.** One lane is selected and expanded; the others stay compact. In the
selected lane: click to add a point, drag to move it (snapping to sixteenths,
Alt to free it), double-click to remove it, drag a segment to bend it, and
right-click a point for line, smooth or hold.

### Growl level and the sub split

Two corrections from re-voicing the bank on 0.2.

**Growl is a level.** `growlLevel` is applied after the growl's clipper and
limiter, just before the sub is added. In the first 0.2 build it sat before the
clipper, so once the growl was clipping it changed the tone (tilt rose by up to
3 dB per octave) and barely changed the loudness. The clipper is now driven only
by the patch, and the growl never exceeds its ceiling at any setting.

**The split follows the note.** `subSplit` replaces the fixed `subFreq`: the sub
is kept below `subSplit · f0` and the growl above it, so the split is a harmonic
number like Reach and Sculpt. With a fixed 120 Hz split the growl came out 3 to
4 dB hotter at A1 than at E1; now a bassline keeps its balance as it moves. The
default, ×2.75, is 120 Hz at F1. The mid/side crossover stays in Hz, because
keeping the low end mono is about speakers and rooms, not the note.

### Native editor ownership

The host owns the top-level window. Drawing Visage directly into that window let it cover standalone controls on Windows and the About sheet on macOS. Visage deliberately ignores a close request for an embedded Mac view. Each plugin instance therefore owns a native child surface whose visibility and bounds follow the JUCE editor.

On Windows a JUCE HWNDComponent confines the native Visage window to the editor bounds so host controls remain visible at any display scale. On Linux the editor embeds its Visage window inside a JUCE XEmbedComponent. The JUCE message loop monitors the Visage X11 file descriptor for rendering and input. On macOS a JUCE NSViewComponent owns the embedded instrument view. Opening About hides the native surface on all three platforms. Closing the sheet or pressing Escape reveals the same instrument without rebuilding its renderer or changing the preset.

## Revision 2, pass 1: voice models, stack and filter

Measured on 1.1 (research Dossier 07): the voices were warped sines, the only
low-pass had no resonance, and with their lanes running most Neuro, Motion and
Talk presets put nearly as much energy between the harmonics as on them. Pass 1
gives the voices a reese core and Reach a resonant filter. A patch that keeps
Sine, a stack of one and the Clean filter in the Post position renders exactly
as before.

### Voice models

`aModel`, `bModel`: Sine, Saw, Pulse, PD. `aShape`, `bShape` replace `oscShape`
and mean, by model:

| Model | Shape |
|---|---|
| Sine | the original warp, `sin(φ + 0.85 s sin φ)` blended in (Beat lock warps against the locked phase) |
| Saw | bends the ramp by the same warp; the step stays at the wrap; PolyBLEP |
| Pulse | width 0.5 down to 0.05; PolyBLEP; DC removed |
| PD | Casio-style resonant phase distortion, `(1 − t)(1 − cos 2πkt)`, `k = 2^(4s)`, restarted each cycle so it stays harmonic |

Every model is phase-modulated by the master and the feedback exactly as the
sine was. PolyBLEP takes the phase's actual advance each sample, so deep PM
(even running backwards) keeps its edges band-limited. A test holds every model,
with one and seven stacked voices, at −45 dB off-harmonic or lower at F1 and A4
in the default patch with detune, Beat and Spread removed and the Ladder at
Resonance 0.5.

### Stack

`stack` (1–7) voices per reese voice and `spread`. Side voice `j` sits at
Szabo's asymmetric offset `j` (`hba::dsp::kSzaboOffsets`) times
`tf::stackCents(offset, spread, beat)`: up to 60 cents at Spread 1 and Beat 1,
Spread squared for a fine low end. Under Beat lock it sits offset × Spread beats
per division away in Hz instead. Side voices sit at 0.85 of the centre, and the
stack keeps the centre voice's power (`hba::dsp::unisonGains`). The centre is
the voice's own phase; on every phase reset the sides restart at the same
golden-ratio spread of phases (`hba::dsp::unisonSpreadPhases`, B's offset half a
cycle from A's), so every note starts the same whatever came before. A stack
shares its voice's tract and fold, which relaxes revision 0.2's rule that
detuned voices never meet in a nonlinearity; A and B still have their own.

### Filter

Reach's fixed Butterworth becomes the filter, its cutoff still Reach × f0.

| Id | Name | Range | Default |
|---|---|---|---|
| `filterType` | Filter | Clean, Ladder, MS-20, Low-pass, Notch | Clean |
| `filterRes` | Resonance | 0–1 | 0.25 |
| `filterDrive` | Filter drive | 0–1 (0–24 dB) | 0 |
| `filterPos` | Filter pos | Pre, Post | Post |

Clean is the original 24 dB/oct Butterworth and ignores Resonance and Drive.
Ladder and MS-20 are `hba::dsp::TptLadder` and `hba::dsp::TptKorg35`: TPT
one-poles whose loop is solved linearly each sample and then saturated, so
self-oscillation (Resonance near 1) stays bounded and tracks the note. The
ladder's passband loss is made up by `1 + 0.4k`. Low-pass and Notch are the TPT
SVF from Butterworth Q up to about 35, with Drive as soft saturation in front.
Pre puts the filter before Tract and Fold; there a Clean low-pass four times
above Reach keeps the fold's harmonics bounded. Type, position and model changes
crossfade over 10 ms; going back to the type still fading out reverses the fade. Lanes gain two targets, Shape (both voices, ±0.5) and Res
(±0.5).

With pass 1, `aModel`, `bModel`, `stack`, `spread`, `filterType` and `filterPos`
joined the parameters that are not automatable; "Parameters" lists all of them for 2.0.

### Measuring harmonicity

`tf::harmonicSpreadHz` gives the off-harmonic tolerance two parts: a flat one
for Sine voices (every partial moves by the carrier's offset) and one that grows
with the harmonic number for Saw, Pulse and PD voices, whose k-th harmonic sits
k times the offset away. Stack side voices count in both. Through the fold and
filter a detuned saw still spreads partials around every harmonic by multiples
of its detune, and the measurement moves with the render window, so presets
with a non-sine voice are held to −15 dB off-harmonic (3 dB under the worst of
the bank when it was voiced) rather than their category's budget; white noise
reads −1 dB. Old presets and sessions that hold one `oscShape` give it to both
voices.

### Interface

Seven columns: Master, Reese A/B, Tract, Fold, Filter, Sculpt, Out.

- Master takes Tract's compact layout: the master sine, then Stack, Spread,
  Punch, Phase reset, Beat lock.
- Each Reese card's title band carries a Model chip, a Shape chip and the
  voice's waveform, drawn from the model with its Shape and PM.
- Filter sits after Fold: a Pre/Post chip, the response drawn over a drag pad
  of Reach (x) against Resonance (y), and Type, Reach, Resonance and Drive rows.
- Out absorbs Mid/side: Growl, Sub, Punch ms, Velocity, then Mid, Side and
  Crossover. The Mid/side curve and its drag pad are gone; Out's scope is a
  line in its title band.

### Presets

The Reese presets except Coupled Reese (the defaults) move to two Saw voices,
a stack of two at Spread 0.6, the Ladder at Resonance 0.25 and half their
Coupling, with Reach set so the balance of 1.6–8 kHz against 100–500 Hz matches
the old preset. New: Two Saw Roller, Seven Saw Wall, Resonant PD Reese (Reese)
and Squelch Ladder (Neuro, the ladder in the Pre position).

