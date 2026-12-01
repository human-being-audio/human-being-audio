# Motion: modulators, shapes and their time

The founder's bar (2026-12-01): "the best modulation system in the world… people need to absolutely love
it", measured against Cableguys ShaperBox and Bitwig's modulators. Every kit product gets the same motion
system from `modules/visage-ui` (`hba/kit/motion.h`) and the shared timing in `hba/dsp/lane_math.h`; a product
supplies its parameters and its engine's telemetry, never its own editor.

## Time: one set of functions, two readers

A modulator's cycle is a **length** in straight note values (`kLaneLengthLabels`: 32 bars … 1/32), a **feel**
that stretches it (dotted ×1.5, triplet ×2/3), and a **speed** read in musical steps (`kLaneSpeeds`: ÷4 ÷3 ÷2
÷1.5 ×1 ×1.5 ×2 ×3 ×4). Speed is a performance control: a set or modulated value plays the nearest step by ratio
(`laneSpeedStep`), so a shape swept by a macro stays locked to the bar — at every twelfth bar every step is
back at its start. **Swing** delays every second sixteenth of the host's clock (`laneSwingWarp`: the first of
each pair takes 50–75 %), so a shape grooves with the drums and its eighths stay put. **Phase** offsets the
cycle. The modes are the shared lane modes: Sync (the host's position), Retrig (from each note), Envelope
(once from the note, held at Sustain, optionally looping to it), Free (Hz) and Free R.

- The engine and the editor call the same functions: `resolveLaneTime` → `LaneTime` (what the editor draws its
  grid, timeline and labels from) and `laneTimePhase(time, clock)` (what both play). A product puts one
  function in its core that builds its lanes from its parameters (Tract Form `tf::modTime`, Valence
  `vl::lfoTime`); the engine reports the `LaneTime` it played (modulation included), the clock it read and what
  it sent, and the kit model forwards them (`curveTime`, `curveClock`, `curveSend`, `curveDepth`).
- Free modes may integrate their phase (Valence does, so a rate route never jumps); the editor then draws from
  the reported phase forward, not from a formula.
- Defaults (`feel` 0, `speed` 1, `swing` 0.5) leave every lane bit-identical to before, so products that do not
  use them (Lineage, Pole Field, Prism Vein, Cutline) are untouched. `modules/dsp/tests/MotionTests.cpp` holds
  that, the steps, the swing and `laneTimePhase == resolveLanePhase` to the bit.
- Live's 64-automatable limit: Speed is host-automatable where the budget allows (Valence), and a modulation
  destination everywhere, so a macro (host parameters 0–7) performs it. Phase and swing are destinations.

## The page (kit `addMotionValues` + `addMotion`)

| Place | What |
|---|---|
| Left | shape tokens (the nine lane shapes), mode tokens, Loop to sustain, the product's own (Valence: MOVES; Tract Form: On, FOLLOW, RATIO) |
| Centre | the curve editor: tool bar (POINT, DRAW, LINE, GRID; INVERT, REVERSE, MIRROR, ×2, ‹ ›, RANDOM), the shape on its own grid (bars, beats, the snap grid), the playhead and the value it is at, OUT (depth bracket and what it sends now), and the timeline under it: the next bars as played, speed, swing (its swung sixteenths ticked) and phase included |
| Right, rows 0–2 | LENGTH (RATE in Hz when free) · SPEED; FEEL · PHASE; SWING (SUSTAIN for an envelope) · DEPTH |
| Right, row 3 | the shape strip: ‹ name › (step through its bank, one click each), ★, SAVE, BROWSE |
| Over the page | the shape browser (BROWSE or the name): banks down the left, tiles with a live playhead on the one playing; click plays (and stays open), double-click plays and closes; ★ on hover; right-click yours to rename, replace or delete; Save shape |

Call `addMotionValues` before `addMotion`, and `addMotion` last: its browser must draw over the page. Set a
page's own `onDraw`/`onTick` before them (they chain onto what is there).

## Editing

- POINT: click adds a point, drag moves it, drag a line to bend it, double-click deletes, right-click a point for
  Hold / Line / Smooth / Delete. DRAW (pencil) paints a held step per grid cell, filling cells a fast stroke
  skips. LINE draws a straight line between press and release. Shift is free (off the grid) throughout.
- GRID: 1/4 … 1/32 and triplets of the shape's own bars (÷n of the cycle when it is shorter than a bar); a
  multi-bar shape snaps to all its sixteenths. Heights snap to `valueSteps` levels.
- Whole-shape edits (`hba/dsp/curve_ops.h`, tested to do exactly what they say): invert, reverse (exact, a
  hold's jump a hair late), mirror (palindrome), ×2 (twice in the cycle), nudge one grid step, random (holds,
  glides, mixed in turn). Each is one undo step; one too many points says so rather than truncating.
- A built-in wave is drawn as it plays; touching it turns it into points and the modulator to Custom, in one
  undo step. A gesture's undo step begins with its first change, not its first click.
- Curves hold `kMaxCurvePoints` = 64 points: two bars of sixteenth gates.

## Shapes

- Factory banks (`shape_banks.cpp`, `factoryBanks()`): Basics, Pumps, Gates, Rhythms, Wobbles, Risers, Bounces,
  Stutters, Euclidean, Random — about ninety. A shape made for a length longer than a bar carries it
  (`Shape::quarters`) and playing it sets the modulator's length and feel (`setCurveQuarters`, joined to the same
  undo step).
- The player's shapes and favourite shapes (factory ones too, keyed "Bank/Name") live in one file per product,
  `~/Music/Human Being Audio/<Product>/Curves/Shapes.json` (`hba::core::ShapeLibrary`), read fresh before every
  write. A saved shape keeps its length (length × feel, not speed). A product that keeps no favourites leaves
  `shapeLibrary` alone and starring says it cannot.

## Tests

- Truth: each product's engine reports its phase over a played timeline equal to `laneTimePhase` of what it
  reports (1e-6), at lengths × feels × speeds (between steps too) × swing × phase, Sync and Retrig; speed stays in
  sync; a macro route to speed plays the stepped speed; swing moves a gate's second sixteenth late.
- Scripts (`tests/ui/scripts/motion.txt`): the tools, the edits, the browser, saving and starring, with
  `expect curve.N.points`, `curve.N.at.X`, `curve.N.played`, `shapes.user`, `shapes.favourites` and every gesture
  closed.
