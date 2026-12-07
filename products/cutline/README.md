# Cutline

Cutline is a drum sequencer whose grid is exactly what plays, with a PLAY pad for performing and a MIDI slicer for
your own chords and clips. It sends MIDI to any drum instrument and has a small audition kit of its own. By
[Human Being Audio](https://humanbeingaudio.com).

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
- **Play**: the PLAY pad and audition pads for every lane.
- **Slicer**: MIDI Slicer mode and its styles, and the strum.
- **Output**: the kit map, each lane's note on a keyboard (drag a lane to give it its own note), the audition kit.
- **Motion**: two Motion modulators, the matrix and the responses.

## PLAY

Six programs, locked to the grid. They engage on the next 1/16, release at once, and return to the pattern in phase.

| Pad | X | Y |
|-----|---|---|
| Repeat | window: 1, 1/2, 1/4 or 1/8 beat | gate length |
| Roll | 1/8, 1/16, 1/16T, 1/32; velocity rises from 72 to 120 across each bar | lane: kick, snare, closed hat (bottom to top); the other lanes keep playing |
| Density | Density, while held | Dynamics, while held |
| Rate | 0.5x, 1x or 2x | under 30% kick and snare; over 70% no kick |
| Drop | four zones: silence; kick only; kick and snare; everything except kick | none |
| Fill | none: while held, every bar plays its fill | none |

The pad draws the notes Cutline sent, one row per lane, fading over a bar. Pad MIDI (notes 60 to 65, C4 to F4 with
C4 = 60) and XY to CC are off by default. Bypassing Cutline sends a note-off for every note it has sounding.

## Macros, Motion and the matrix

The first eight host parameters are macros, the bank Live and Push show first. Each is a source in a 16-route matrix,
and every factory preset ships its own eight. Routes reach Density, Swing, Dynamics, Velocity, Gate, Shift, Strum and
the Motion modulators' own settings; each route can carry a response curve. The two Motion modulators are shapes in
note values on the host's bars (length, feel, speed, swing, phase, depth; ninety factory shapes and your own), sent to
routes, and optionally out as CC74, CC1, CC11, CC71, channel pressure or pitch bend. Every destination is read once per
block, and the grid resolves with the values the engine reports, so a macro or a Motion build shows on the grid as it
plays.

## Drag out

The stage's corner hands the edited scene's clip to the host, as long as it takes to loop: the pattern's bars, or with
a fill every 2 to 16 bars the whole cycle, so each fill is in it where the engine plays it. MIDI is what the engine
plays from bar 1, rendered through it (macros, routes, Motion and Shift included; a test compares it note for note);
WAV is the audition kit playing it. Both are rendered twice and the second pass kept, so the loop's start carries
the end's tails and a hit pushed early by a flam, a nudge or Shift sits at the clip's end.

## MIDI Slicer

Plays the notes you hold through a literal gate strip of up to 32 steps: Stab Chop, Strum / Flam, Break Arp, Bass /
Stab, or Clip Slice for a captured clip.

## Factory content

The library contains 79 patterns, 17 fills and 50 factory presets, each with its own eight macros. The preset builder
in `tools/build_presets.py` maps patterns to scenes; `tools/assign_macros.py` writes the macros.

## Files

Patterns and presets are JSON with `"format": 3`. A preset carries its parameters, `macroNames`, `modMatrix` and the
Motion curves beside its groove bank.

## For developers

- `engine` preset: core, engine and their tests, no JUCE or Visage. `dev` preset: everything.
- `cutline-render --preset preset.json` renders a preset to MIDI (`--mid out.mid`) or its audition kit to a 32-bit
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

`AGPL-3.0-or-later`. See [LICENSE](LICENSE).
