# The skin

How Livecut Redux's editor looks, and the rules that keep it that way. The
editor is a Visage UI in `ui/` with no JUCE dependency; the plug-in hosts it
through `src/PluginModel.cpp`, and `ui/src/fake_model.cpp` stands in for the
plug-in in headless snapshots.

## The idea

Livecut cuts audio, so the pad is cut card. The editor uses the studio's dark
chrome (`modules/visage-ui`, `hba/ui/theme.h`), and the only strong colour on
it is a program's: the pad is a sheet of the program's colour with a picture
drawn on it in pieces of that colour. Each of the eight programs has its own
colour and its own picture, so you can tell what is playing from across the
room. The original Livecut (2004) was a white panel with orange controls; Cut's
orange comes from it.

## Rules

- **Colour belongs to the programs.** Controls use the studio chrome. Outside
  the pad, a program's colour marks its tab, the pad's dock controls and the
  block being cut on the phrase tape.
- **A control's name is its label.** The pad has no helper text: its only
  captions are the two axis tags, which say what X and Y do in the program,
  and the MIDI note on each tab. Every control has a name and a keyboard path,
  so screen readers reach it (each end of a min/max range is its own control).
- **Motion keeps time.** While the pad cuts, its art follows the host's beat,
  in the host's meter; each new block of cuts kicks the art and sends a ring
  out from the pointer. A program change crossfades the pad (180 ms).
- **No pictures in files.** Everything on screen is drawn in code, so it stays
  sharp at any size. The only binary assets are the shared Inter font and the
  app icon.

## Where things live

- `ui/src/theme.h`: Livecut's tokens on top of the studio theme: `accent`
  (`#FF6B1A`), the eight program colours (`colour::program`), `onColour` for
  marks on a program's colour, and the `Context` every control draws with.
- `ui/src/pad_art.cpp`: one scene per program, each a pure function of an
  `ArtMotion` (beats, the two axes, the last block's kick), plus the wordmark.
  To add a program, give it a colour in `theme.h`, a scene here, and a tab name
  and MIDI note in `pad_panel.cpp`, whose tab row is fixed at eight.
- `ui/src/pad_panel.cpp`, `classic_panel.cpp`, `top_bar.cpp`, `phrase_tape.cpp`:
  the two surfaces, the header (presets, undo, A/B, surface switch, Sub Anchor,
  Limiter and the output meter) and the phrase tape.
- `ui/src/controls.cpp`: Livecut's sliders, range sliders, pills and segmented
  switches, built on `hba::ui::ParameterControl` so the plug-in's accessible
  controls find them.

## Type

One family, [Inter](https://rsms.me/inter/), from the shared studio font
bundle (`hba::ui::fonts`), at the studio sizes in `hba/ui/theme.h`.

## Reviewing a change

`lc-ui-snapshot` renders the editor without a host:

```sh
lc-ui-snapshot --surface pad --program 3 --out pad-suction.png
lc-ui-snapshot --surface classic --tab 2 --out classic.png
```

Snapshots are stills; to judge the motion, load the plug-in in a host.
