# Cutline

Cutline is a drum machine and sequencer whose grid is exactly what plays, with a PLAY pad for performing and a MIDI
slicer for your own chords and clips. Each lane plays a drum Cutline synthesises itself, and the same beat goes out as
MIDI to any drum instrument. By [Human Being Audio](https://humanbeingaudio.com).

## The grid is the truth

Literal steps on 8 lanes, in three layers: Core, Groove and Detail. Nothing in playback is random. One function,
`resolveBar`, decides what sounds, and one, `forEachHit`, decides when; the engine plays from them and the grid draws
from them. Each lit step is drawn where it lands (Swing, nudge, the lane's pocket, ratchets and flams) and as tall as
the velocity it sends; Core is full ink, Groove less, Detail least; a step that Density or a mute silences is an
outline; a fill step is in Cutline's light. The notes the engine actually sends light up over the grid as they go out.

A test plays every factory preset through the engine and checks that every hit the grid draws is a note the engine
plays, within one sample and at its exact velocity (`tests/ui/UiTruthTests.cpp`).

Playback follows the host: the position is read from the host's beat position every block, so loops, jumps, tempo
changes and pre-roll land where they should. Swing, routed or automated, is taken once per bar, so a hit is never
played twice or dropped when it moves.

## Drawing

- Click an empty cell: a step with the brush's layer (Core 112, Groove 96, Detail 64). Drag along a lane to paint.
- Drag a lit step sideways to erase it and the steps after it; up and down for its velocity; click it to clear it.
- Option-drag a lit step to nudge it (1/96 beat steps); Option-click for a flam; Shift-click for a ratchet.
- Right-click a step for its layer, ratchet, flam and nudge; right-click a lane's name for its loop length and pocket.
- Each press is one undo step.

## The pages

Along the stage's foot, each station opens a page; every page puts its choices on the left, a picture you play in the
centre and its values on the right.

- **Groove**: Density, Swing and Dynamics, each a picture. Density is a ladder of hits a bar as it rises (the
  engine's own ranking), Swing is one beat as played, Dynamics is written velocity against what plays. Velocity,
  Gate and Shift beside them; Rate and when scenes switch on the left.
- **Fill**: when the drawn fill takes over the end of a bar (Off, or every 2, 4, 8 or 16 bars), and the phrase as it
  will play. Click a bar to fill every that many bars. Fills are off by default; a lane with nothing drawn in the fill
  keeps playing the pattern.
- **Lanes**: one drum in exact time: its pocket (the whole lane earlier or later), its own loop against the pattern,
  mute and solo, and the note it sends.
- **Kit**: one page for each lane's drum and one for the bus (below).
- **Play**: the PLAY pad, audition pads for every lane, and Keys: what notes played in do to the kit.
- **Slicer**: MIDI Slicer mode and its styles, and the strum.
- **Output**: the kit map, each lane's note on a keyboard (drag a lane to give it its own note), and the kit's level.
- **Motion**: two Motion modulators, the matrix and the responses.

## The kit

Each lane plays one of five engines: Oscillator (a swept oscillator with wave, FM and click), Resonator (a struck body's
24 modes, `hba/dsp/modal.h`), Noise (tuned noise with a body and a snap), Metal (six square waves at a cymbal's ratios)
and Clap (bursts of filtered noise). Every voice has pitch, decay, level, three engine controls, a pitch sweep, pan and
a send to the bus's filter; the bus adds Drive (a saturator made up so the kit keeps its loudness), Glue, Pump (the
kick ducks the rest) and two shelves. A voice's page draws its next hit as it will play, the routes applied, frequency
over time with the lines `cl/kit.h` computes, and its handles set pitch, decay and the sweep; the bus's page draws a
quiet sine's gain through the filter, Drive and the shelves, at the host's rate. Click a lane's name to open its drum.
New kit draws every lane a voice from what that lane's drum can be, and trims it to the kit's level; Mutate, in the
top bar, varies the kit as one undo step within the level limit. Tests strike each engine and measure its pitch and
its 60 dB fall against the lines drawn, play a quiet sine through the bus against its picture at 48 and 96 kHz, and
hold every voice's level across sample rates (`tests/engine/KitTests.cpp`).

As a VST3 or a CLAP, Cutline exposes nine stereo outputs: `Output` (Main) plus one stereo aux bus for each lane (`Kick`,
`Snare`, `Ghost`, `Clap`, `Closed hat`, `Open hat`, `Perc A`, `Perc B`). The Standalone app has Main alone, so every
lane plays there. Choose a lane's destination with **Output** on its Kit page. The session keeps it, and loading a
preset leaves it alone. Lanes routed to an enabled aux bus render dry (bypassing the Main bus filter, Drive, Glue, EQ
and Drop DJ filter), while Kick on an aux bus still triggers Pump for lanes left on Main. Any lane routed to a disabled
aux bus falls back to Main, and the MIDI Slicer stays on Main. The top bar's meter reads Main only, and a WAV dragged
out mixes every lane through it. The Audio Unit remains a pure MIDI FX (`kAudioUnitType_MIDIProcessor`) with no audio
outputs.

## PLAY

Six programs, locked to the grid. They engage on the next 1/16, release at once, and return to the pattern in phase.

| Pad | X | Y |
|-----|---|---|
| Repeat | window: 1, 1/2, 1/4 or 1/8 beat | below the middle the repeats fall to a quarter of their velocity and an octave down over the bar; above it they rise back to as played |
| Roll | 1/8, 1/16, 1/16T, 1/32; velocity rises from 72 to 120 across each bar | lane: kick, snare, closed hat (bottom to top); the other lanes keep playing |
| Density | Density, while held | Dynamics, while held |
| Rate | 0.5x, 2/3x, 1.5x or 2x | under 30% kick and snare; over 70% no kick |
| Drop | four zones: silence; kick only; kick and snare; everything except kick | a DJ filter on the kit: low-pass to 180 Hz below the open middle, high-pass to 3 kHz above |
| Fill | while held every bar plays its fill, each hit ratcheted 1 to 4 times | a crescendo through the fill from 30% |

The pad draws the notes Cutline sent, one row per lane, fading over a bar. Pad MIDI (notes 60 to 65, C4 to F4 with
C4 = 60) and XY to CC are off by default. Bypassing Cutline sends a note-off for every note it has sounding and ends
its own kit's ring.

Click the pad and the keyboard plays it: 1 to 6 pick the program, the arrows move the puck (Shift finely) and Return
holds; every other key goes to the host. Its menu learns a MIDI controller for X, Y or the program. Keys sets what
notes played in do: Lanes strikes the lane on its note; Pitch plays the Keys lane a semitone a key from C4; RND gives
every key its own variation of it; Roll repeats it while held, 1/4 on C up to 1/128T on B; Flam plays a grace hit
before it, 50 ms on C closing to 6 ms on B.

## Macros, Motion and the matrix

The first eight host parameters are macros, the bank Live and Push show first. Each is a source in a 32-route matrix,
and every factory preset ships its own eight. Routes reach Density, Swing, Dynamics, Velocity, Gate, Shift, Strum, the
Motion modulators' own settings, every voice of the kit and its bus; each route can carry a response curve. The hit's
velocity, a random value for each hit, the mod wheel and pitch bend are sources too. The two Motion modulators are
shapes in note values on the host's bars (length, feel, speed, swing, phase, depth; a library of factory shapes and
your own), sent to routes, and optionally out as CC74, CC1, CC11, CC71, channel pressure or pitch bend. A voice reads its
routes when it is struck; every other destination is read once per block, and the grid resolves with the values the
engine reports, so a macro or a Motion build shows on the grid as it plays.

## Drag out

The stage's corner hands the edited scene's clip to the host, as long as it takes to loop: the pattern's bars, or with
a fill every 2 to 16 bars the whole cycle, so each fill is in it where the engine plays it. MIDI is what the engine
plays from bar 1, rendered through it (macros, routes, Motion and Shift included; a test compares it note for note);
WAV is the kit playing it. Both play with the mod wheel and the pitch bend where they are when you drag; Cutline sends
neither on to the instrument, so the MIDI clip has no events of theirs. Both are rendered twice and the second pass
kept, so the loop's start carries the end's tails and a hit pushed early by a flam, a nudge or Shift sits at the
clip's end. While the clip has nothing in it (no steps, or in the MIDI Slicer no chord held or Clip Slice, whose phrase
is what the plug-in heard) the corner is greyed and hands nothing over; MIDI stays on where Motion sends controllers.

## MIDI Slicer

Plays the notes you hold through a literal gate strip of up to 32 steps: Stab Chop, Strum / Flam, Break Arp, Bass /
Stab, or Clip Slice for a captured clip. The phrase is as long as the scene's pattern (1, 2 or 4 bars, set over the
gate); gate steps past its end are dimmed, as they do not play. A gate step takes a drum step's gestures, nudge
included, except that Option-click strums the chord.

## Factory content

The library contains 120 patterns, 17 fills and 100 factory presets, each with eight named macros. The first 56
keep their host program numbers and their sound at rest. The next 44 include 12 two-bar Call & Response grooves,
12 one-bar Turnarounds, eight Minimal beats and 12 more MIDI Slicer presets, bringing the slicer total to 19.
In each of the new presets the mod wheel brings in one of the two Motion lanes.

Try Raid on Pirate Reply to trade the first percussion part for a lower, louder answer. On Floor Tom Fall,
Plunge drops both toms and lets the second ring out. These tuning moves shape the internal kit. For a MIDI
instrument, hold a chord on Slicer: Folding Fan and turn Cascade to spread the notes and lengthen their gates.

Each drum kit plays within 1.25 dB of the bank's median level. The preset builder in `tools/build_presets.py`
maps patterns to scenes and gives each preset its kit. `tools/assign_macros.py` writes the matrix assignments.

## Files

Patterns and presets are JSON with `"format": 3`. A preset carries its parameters, `macroNames`, `modMatrix` and the
Motion curves beside its groove bank.

## For developers

- `engine` preset: core, engine and their tests, no JUCE or Visage. `dev` preset: everything.
- `cutline-render --preset preset.json` renders a preset to MIDI (`--mid out.mid`) or its kit to a 32-bit
  float WAV (`--wav out.wav`).
- `cl-ui-snapshot out.png [preset.json] [page] [tab] [--play FRAMES] [--fill]` renders the editor off-screen with the
  real engine playing; `cl-ui-snapshot --script tests/ui/scripts/grid.txt presets/jungle-break.json` drives it (the scripts
  run as tests).
- The Cutline 3 design documents, as they stood before their rules became tests: the
  [groove model](https://github.com/human-being-audio/human-being-audio/blob/dcdb0ea9d67315c5239e4313fc5d2b4fc9f535a3/products/cutline/docs/specs/2026-11-26-groove-model-design.md),
  [grid](https://github.com/human-being-audio/human-being-audio/blob/dcdb0ea9d67315c5239e4313fc5d2b4fc9f535a3/products/cutline/docs/specs/2026-11-26-grid-design.md),
  [pattern library](https://github.com/human-being-audio/human-being-audio/blob/dcdb0ea9d67315c5239e4313fc5d2b4fc9f535a3/products/cutline/docs/specs/2026-11-26-pattern-library-design.md) and
  [PLAY](https://github.com/human-being-audio/human-being-audio/blob/dcdb0ea9d67315c5239e4313fc5d2b4fc9f535a3/products/cutline/docs/specs/2026-11-26-play-design.md) specs, and the groove model's
  [foundation](https://github.com/human-being-audio/human-being-audio/blob/dcdb0ea9d67315c5239e4313fc5d2b4fc9f535a3/products/cutline/docs/plans/2026-11-26-groove-model-1-foundation.md) and
  [cutover](https://github.com/human-being-audio/human-being-audio/blob/dcdb0ea9d67315c5239e4313fc5d2b4fc9f535a3/products/cutline/docs/plans/2026-11-26-groove-model-2-cutover.md) plans.

## Building

```sh
cmake --workflow --preset check
```

Or engine-only without JUCE/Visage:

```sh
cmake --preset engine && cmake --build --preset engine && ctest --preset engine
```

## License

`PolyForm-Noncommercial-1.0.0`. See [LICENSE](LICENSE).
