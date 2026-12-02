# The skin

How Livecut Redux's editor looks, and the rules that keep it that way. It is built on the studio kit
(`modules/visage-ui`, `hba::kit`; the studio's design system is in `.claude/skills/hba-plugin-editor`), in the
family's frame: top bar, stage, deck, macro bar, at 1280 × 800.

## The idea

Livecut cuts audio, so the stage is the cut: the phrase drawn in time, each cut holding the input it replays. A
block's first cut plays the input as it arrives and is drawn in ink; its repeats replay that slice and carry
Livecut's light, OKLCH hue 43, the orange of the original Livecut's controls (2004). Light is the only colour: it
marks repeats, the playhead, the selected thing and modulation.

## Rules

- **What is drawn is what plays.** The stage and the procedure pages draw the engine's reports and, ahead of them,
  the forecast made by the engine's own planner (`src/engine/Forecast.h`), never a guess. A picture of an effect
  draws the function the engine runs (`driveTransfer`, the TPT filters at the engine's rate, `TapeTrajectory`, the
  limiter's `softClip`). `tests/ui/UiTruthTests.cpp` and `tests/engine/TruthTests.cpp` hold them.
- **Still to come is an outline.** A cut that has not played (planned or forecast) is drawn as an outline, without
  input inside it.
- **The page grammar.** Each page: an eyebrow, a title, one line on what it is for, its choices on the left; a
  picture in the centre that is the control (kit `Graph`, handles on what it draws); its values compact on the
  right. Every value a handle moves is also a compact tape you can type, step and right-click.
- **Explain by pointing.** Point at a cut, on the stage or a page, and it says what it is and what it plays.
- **No pictures in files.** Everything is drawn in code; the brand's mark (`brand/build.py`) is drawn in the top bar
  from the same geometry.

## Where things live

- `ui/src/theme.h`: the hue, the context (the focused page and each page's tab).
- `ui/src/phrase.{h,cpp}`: the phrase picture and the forecast cache, shared by the stage and the pages.
- `ui/src/stage.cpp`: the stage, its stations, the Cut hold (Play: Held) and the kept phrase.
- `ui/src/deck.cpp`: the Phrase page, the six procedure pages, Motion, the matrix, the responses, the deck.
- `ui/src/effects.cpp`: Shape, Glitch, Impact, Texture, Resonance and Output.
- `ui/src/kit_model.cpp`, `ui/src/pages.cpp`: the kit's model and frame (macro bar, library, top bar).
- `ui/tools/`: the off-screen harness, the real plug-in behind the editor.

## Reviewing a change

```sh
lc-ui-snapshot out.png presets/jungle-amen-chopper.json 1 0 --play 500
lc-ui-snapshot --script tests/ui/scripts/pages.txt presets/jungle-amen-chopper.json
```
