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
core/     tf_core    Parameter table, Params struct, modulators and matrix, vowels, preset JSON. No JUCE, no Visage.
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
  (Retrig, Envelope and Free R modulators) restart, and with Phase reset the phases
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
- **Velocity**: amp gain `1 − ampVelocity · (1 − v)`. Everything else velocity
  does goes through routes ("Modulation"): the default patch's add 1.5 · 0.35
  octave of Reach and 0.25 · 0.35 of Drive at full velocity, 1.x's Vel sens 0.35.
- **Pitch bend**: ±2, 7, 12, 24 or 48 semitones (`bendRange`); MIDI RPN 0/0 also
  sets it.
- **Expression** is a set of modulation sources, each smoothed: the wheel (CC1),
  pressure (channel aftertouch, poly aftertouch on the sounding note, or MPE
  pressure) and slide (CC74 or MPE, 0 at 64). With MPE each channel keeps its own
  bend, pressure and slide and the sounding note's channel plays (channel 1, the
  MPE master, always does). The default patch routes them as 1.x wired them: the
  wheel adds up to 0.35 to Drive; pressure up to 0.35 to Coupling and 0.3 to
  Sculpt resonance and an octave of Sculpt; slide offsets Morph by ±0.5. CC64
  holds notes; CC121 resets the controllers.
- **Modulators** ("Modulation"): Sync modulators read the host position, phase
  `frac(ppq / lengthInQuarters + phase/360)`; when the host is stopped the
  clock runs from note-on at the host tempo. They are defined once, in
  `core/include/tf/modulators.h`; the engine plays them and the interface draws them.

## Parameters

Stable string ids: 143 in all, 64 automatable (Live shows an empty device panel
above 64). The eight assignable macros are the first eight (Push and Live's first
bank). Not automatable: `punchMs`, `aModel`, `bModel`, `stack`, `spread`,
`tractPos`, `filterType`, `filterPos`, `sculptMode`, `ampAttack`, `ampDecay`,
`ampRelease`, `ampVelocity`, `limit`, `quality`, `playMode`, `glideMode`,
`bendRange`, `octave`, and every modulator field but Depth. The routes and the
macros' names are session state, not parameters ("Modulation").

| Id | Name | Range | Default |
|---|---|---|---|
| `macro{1..8}` | Macro 1–8 | 0–1 | 0 |
| `coupling` | Coupling | 0–1 | 0.72 |
| `beat` | Beat | 0–1 | 0.38 |
| `reach` | Reach | ×2–×256, log | ×66.7 (×96 at full velocity) |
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
| `drive` | Drive | 0–1 | 0.3325 (0.42 at full velocity) |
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
| `ampVelocity` | Velocity | 0–1 | 0.21 |
| `limit` | Limit | off/on | on |
| `ceiling` | Ceiling | −12–0 dB | −0.3 |
| `quality` | Quality | 2×, 4×, 8× | 4× |
| `mod{1..6}On` | Mod | off/on | on |
| `mod{1..6}Rate` | Rate | 32 bars … 1/32 straight, below | 1/8, 1/4, 1/8, 1/2, 1/2, 2 bars |
| `mod{1..6}Phase` | Phase | 0–360° | 0, 90, 180, 270, 0, 0 |
| `mod{1..6}Depth` | Depth | −1–1 | 0.62, 0.79, 0.46, 0.38, 1, 1 |
| `mod{1..6}Shape` | Shape | Sine, Triangle, Ramp up, Ramp down, Square, Steps, Custom, Drift, ADSR | Sine; ADSR, Drift for 5, 6 |
| `mod{1..6}Follow` | Follow | Own, Mod 1–6 | Own |
| `mod{1..6}Ratio` | Ratio | ÷4, ÷3, ÷2, ×1, ×2, ×3, ×4 | ×1 |
| `mod{1..6}Mode` | Mode | Sync, Retrig, Envelope, Free, Free R | Sync; Envelope for 5 |
| `mod{1..6}Hz` | Hz | 0.01–20 Hz, log | 0.5 |
| `mod{1..6}Sustain` | Sustain | 0–1 of the cycle | 1; 0.7 for 5 |
| `mod{1..6}Loop` | Loop | off/on | off |
| `mod{1..6}Feel` | Feel | Straight, Dotted, Triplet | Straight |
| `mod{1..6}Speed` | Speed | ÷4–×4, log, played in steps | ×1 |
| `mod{1..6}Swing` | Swing | 50–75 % | 50 % |
| `playMode` | Play mode | Mono, Legato | Legato |
| `glideMode` | Portamento | Always, Legato | Legato |
| `bendRange` | Bend range | ±2, 7, 12, 24, 48 st | ±2 |
| `octave` | Octave | −2, −1, 0, +1 oct | 0 |

`quality` is a machine setting: presets do not restore it and undo does not
record it.

## Modulation

Six modulators, a matrix of 32 routes, and eight macros ("Revision 2, pass 2").

**Modulators.** Rates, the cycle in straight note values: 32 bars, 16 bars, 8 bars, 4 bars, 2 bars,
1 bar, 1/2, 1/4, 1/8, 1/16, 1/32. **Feel** stretches it: Dotted ×1.5, Triplet ×2/3 (1/8 Triplet is the
old 1/8T). **Speed** reads the cycle faster or slower in musical steps (÷4, ÷3, ÷2, ÷1.5, ×1, ×1.5, ×2,
×3, ×4; a value between two plays the nearer by ratio, and shows that step), in either clock domain (it
multiplies a Free rate too), so the shape stays on the grid wherever it is set or swept; a follower plays
its leader's cycle at its ratio and its own speed. **Swing** delays every second sixteenth of the tempo
clocks (Sync and Retrig) to `swing` of the pair (50 % straight, 2/3 a triplet shuffle, 75 % the most) and
leaves every eighth in place. Feel, speed and swing are the studio's shared lane time (`hba/dsp/lane_math.h`);
at their defaults they change nothing, bit for bit. Speed and swing are destinations (speed on the octaves
scale, two octaves at full depth: ÷4–×4). The engine reports each modulator's time as it plays it and the
clock it reads (`ModulationState::modTime`, `modClock`), from which the editor draws its grid and playhead.
`Steps` holds eight values per cycle from a
fixed hash of the modulator and step index, so each has its own pattern and it
repeats identically on every pass. `Drift` eases to a new random level every
cycle, `ADSR` rises, falls to a plateau at 0.6, holds and releases to zero.

Modes: **Sync** runs on the host position; **Retrig** on a clock restarted at
each new note; **Envelope** plays one cycle from the note start (Phase sets where
it starts) and holds its end; with Sustain below 1 it stops at that point of the
cycle while the note is held (with Loop, runs from the start to it and round
again) and at the release plays on from it to the end; **Free** runs at
`mod{n}Hz` on its own running clock, free of tempo and transport; **Free R** is
Free restarted at each new note. A modulator following a Free or Free R one runs
on its leader's clock at the ratio. Drift in the modes that restart on notes is
seeded from the note and the note count, so a render repeats exactly.

A modulator sends its shape times `depth` times `motion` (zero when off).

**Sources**: the six modulators, Velocity (0–1), Note (−1 at MIDI 0, 0 at 36, 1
at 72), Wheel, Pressure (0–1), Slide (−1–1), Random (one level per note, seeded
like Drift) and the eight macros (0–1).

**Destinations**: every continuous parameter but the macros and the Free rates.
A route at amount 1 with its source at 1 moves its destination by the reach the
parameter table gives it: two octaves for a parameter on a log scale (one for
the ratios, Sculpt spread, Crossover and Sub split; the amp times and Punch time
move by octaves too), half the range otherwise (±0.5 of an amount, ±1 of a
bipolar one, ±180° wrapping for a phase), with the 1.x lane spans kept: ±90° for
the voices' phases and ±18 st for Shift. Routes on one destination add; the sum
is applied to the destination's smoothed value and clamped to its range, or
wraps. `core/include/tf/modulation.h` holds the table once (`modDestInfo`); the
engine applies it and the interface draws it.

**Response maps.** A route can bend its source through a map (`hba::dsp::MapCurve`:
up to 16 shaped breakpoints, holding its ends): the source's position across its
range (a bipolar source's −1…1 spread over it) to what the route sends (−1…1),
which the amount then scales (`tf::routeSend`). A route without a map sends its
source as it is, bit for bit what it did before maps; every route starts that
way. The engine evaluates each map every control period, as `tf::modSums` does
for the interface.

**One path.** Every control period the engine evaluates the sources, sums the
routes per destination, and computes every parameter as played from its base
(smoothed over 10 ms in its own domain: log for octaves, the short way round for
phases) moved by its sum. The DSP reads only those values, sounding or idle, and
the interface sees the same copy (`ModulationState`).

**Default routes** (the default patch, Coupled Reese): Mod 1 on both voices'
phases (opposite ways), Mod 2 on Morph, Mod 3 on Drive, Mod 4 on Beat, then 1.x's
expression: Velocity on Reach (0.2625) and Drive (0.175), Wheel on Drive (0.7),
Pressure on Coupling (0.7), Sculpt (0.5) and Sculpt resonance (0.6), Slide on
Morph (1). Reach and Drive sit where a velocity-0 note plays them, so a
full-velocity note plays 96 and 0.42.

**Macros.** Eight host parameters, the first eight, each a source. Every factory
preset has its own eight, named for what they do in that sound and measured to be
audible across their travel (the table in `tools/assign_macros.py`). Macro 1 is
the main tone move and macro 8 width or space; the six between are what is most
characterful about that preset. The default patch's are Reach, Growl, Talk,
Motion, Coupling, Sculpt, Sub, Width. They start at 0, so a preset sounds as
designed until one is turned up.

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

Built on the studio kit (`hba_studio_kit`), as every HBA editor is. Resizable at a
fixed aspect ratio: designed at 1280×800 logical pixels, minimum 960×600
(`tf/ui/editor.h`). Four bands, top to bottom:

- **Top bar**: the kit's. The wordmark and mark (they open the studio About
  page), the preset name with previous/next, the preset menu (categories, Save
  User Preset, A/B copy), the library, Undo, Redo, A/B, and the output meter
  with the limiters' gain reduction.
- **Stage**: the held sound. The voice is phase-locked to the note, so two
  periods of the output stand still in Tract Form's light, with the growl behind
  them and the locked sub sine beneath. Drag it to play it: sideways moves Morph,
  up and down moves Drive. Under it the signal path as eight stations (Play,
  Voices, Tract, Fold, Filter, Sculpt, Sub, Output), each with a small live
  picture and a word on what it is doing; each opens its page in the deck.
- **Deck**: the page in focus. A station's page is a display that is the control
  (the kit's `Graph`), with its values beside it as compact tapes and its choices
  on the left.
  - Play: the kit's voicing section (Mode, Portamento, Glide, Bend, Octave,
    Quality), the glide and Punch's throw drawn, and the amp envelope.
  - Voices: one cycle of the master as each Reese voice plays it, the stack
    fanned out behind; drag a wave sideways for its phase, up or down for Shape.
  - Tract: the formant response as played between the two vowels it morphs
    across, and those vowels on the vowel chart; Morph rides the line between.
  - Fold: the shaper's transfer and one cycle of a sine through it; sideways for
    Drive, up or down for Asym.
  - Filter: the response over Reach's range of harmonics, over the output's
    spectrum; the handle is the cutoff, sideways for Reach and up for Resonance.
  - Sculpt: the bank's response over the first 64 harmonics; the handle is the
    first band.
  - Sub: where the sub hands over to the growl, and the sub against one cycle of
    the master (Fit, Warmth).
  - Output: the stereo field over frequency, Squash and the ceiling as a level
    curve with the gain being taken off now, the phase scope, and Bounce WAV.
  - Motion: a page for each of the six modulators (its shape on its musical grid
    with what it plays now, its timing and depth, and the shape shelf), the
    matrix, and the responses (each route's own curve over its source's travel).
  - The preset library (the kit's: search, favourites, and fingerprints measured
    by rendering each preset) takes the deck over from the top bar.
- **Macro bar**: the eight macros with their live modulation, then the held note
  and the voicing summed up; the summary opens Play.

Modulation is the kit's: right-click any control for its routes, carry a source
onto a control, or Alt-drag a control for the selected source's depth.

No taglines, legends or helper text. Everything is drawn as vectors; no bitmaps.
The "Interface" notes under the revisions below record the editor before the kit.

`ui` reads and writes through `ui::Model`: real-valued get/set with gesture
begin and end (`beginNudge` for a mouse-wheel or arrow-key step, so a burst on
one control is one undo step), modulator curves (`setModCurve` writes a modulator's curve as one undo
step), the routes and the
macros' names (one undo step each), preset operations, history, offline WAV
rendering, and a `Visuals` snapshot (scope, stereo field, spectrum, levels, gain
reduction, current note, and the engine's `ModulationState`: each modulator's
value and phase, each source and route, every parameter as played). The
plugin publishes the engine's per-block status whole
(`hba::host::TelemetryChannel`), so the interface never pairs one block's gate
with another block's note. `FakeModel` drives headless rendering.

**History**: the processor owns undo/redo (64 steps per A/B slot) and A/B, so
they survive closing the editor. A step holds the parameters, curves, routes,
macro names and preset name. A parameter gesture, preset change, matrix edit,
rename or A/B copy is one step; curve drags and nudge bursts coalesce within 450 ms. Restoring a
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
and `category`, `mod{n}Curve` for each modulator that plays a drawn curve,
`macroNames` (eight names) and `modMatrix` (the routes, each `{"source": "Mod 1",
"dest": "reach", "amount": 0.5}`, plus `"map"`, `[x, y, tension, segment]` points, on a
route that bends its source). Missing ids take the default; a preset
without `modMatrix` plays the default routes. 58 factory presets are embedded in the binary;
user presets live in `~/Music/Human Being Audio/Tract Form/Presets/`. Categories,
in menu order: Reese, Neuro, Talk, Sub, Motion, Pluck & Stab, then User.

## Verification

Engine properties, each a Catch2 test:

- **Sub stability**: output low-passed at the sub split, 50 ms Hann-weighted RMS
  varies by less than 0.25 dB while all modulators run at full depth, on the default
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

Pictures: each deck picture draws a law in `core` that the engine runs too
(`tf/filter_law.h`, `sculpt_law.h`, `tract_law.h`, `fold_law.h`, `sub_law.h`), for
the note playing (F1 before any) at the rate the engine runs it.
`tests/engine/PictureTruthTests.cpp` plays sines through the engine's own filters,
bank, tract, folder and sub (`hba/dsp/probe.h`) at 48 kHz × 2 and × 4 and 96 kHz
× 2 and holds them to the pictures: the Filter, Sculpt and Tract responses within
0.05 dB (small-signal, bilinear at the oversampled rate, Drive's gain included,
nothing from the host's Nyquist up; Sculpt shows channel A), the fold on a sine
within 0.01 of full scale (ADAA2's smoothing), and the sub at the output, Warmth's
harmonics through the LR4 at the split, within 0.05 dB and 1°. The handles sit on
their curves: the filter's cutoff (the Notch's on its wall at 0.9 × the cutoff;
a height asks for the Resonance that makes it), Sculpt's first band (in Bell a
height asks for the Depth that makes it; in Phaser and Comb Depth follows the
pointer's travel) and the Tract's first formant.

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

## Revision 2, pass 2: Movement

Dossier 07's second pass: movement that is slow, deep and played, through one path. "Modulation" has the
definitions; this records what changed.

- **Six modulators replace the four lanes**, keeping their machinery (`hba::dsp` lanes: shapes, drawn
  curves, Sync, Retrig, Free, Free R, Follow and Ratio). 1-Shot becomes **Envelope**: the same, plus a
  Sustain point and a Loop, and a release that plays the rest of the cycle. Rates reach 32 bars, Free goes
  down to 0.01 Hz, and two shapes join: **Drift** (smooth random) and **ADSR**.
- **Routes replace the lane Target and the wired expression.** 32 slots of source, destination and
  amount, in the session and in presets, not host parameters (Live's 64-parameter rule). Sources are the
  modulators, Velocity, Note, Wheel, Pressure (MPE included), Slide (MPE included), Random and the macros;
  destinations are every continuous parameter. The default routes reproduce 1.x's lanes and expression
  exactly: the factory bank renders within −90 dB of 1.x's (Squelch Ladder, the worst, from rounding), and
  `tf-render --metrics` reads the same to two decimals for every preset.
- **Vel sens is gone**: velocity routes on Reach and Drive (with both lowered to where a velocity-0 note
  plays them) and the amp envelope's `ampVelocity` (0.6 × the old Vel sens) do its work.
- **Eight assignable macros** are the first eight host parameters. Coupling … Width move to 9–16 and stay
  automatable; to stay at 64 automatable, `limit` stopped being automatable (with the dossier's
  "positions, types and rates stay put" rule, it is a setting rather than a performance control).
- **32 slots, not the dossier's 16.** The default patch needs 23 routes (5 for its modulators, 7 for 1.x's
  expression, 11 for its macros) and the busiest factory preset 24, so 16 could not hold 1.x's sound and
  the macros together.
- **One path**: the engine's hand-written lane targets, the expression formulas and the idle block that
  recomputed eight values are gone; every destination's value comes from `tf::fromModDomain` over its
  routes' sum, and the DSP reads only that. One table-driven test covers every destination (moved audibly
  by a modulator and by a macro, in range, block-size independent), and another holds the sub steady
  whatever the modulators move in the growl.
