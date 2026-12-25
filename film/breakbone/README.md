# Breakbone in Ableton Live · Take a drum break apart

A 6:24 walkthrough at 30 fps, 48 kHz. Every demo is Breakbone 0.2.0, which is still in development, playing in Live 12.2.7, picture and sound from the same take. Everything runs at 171.43 BPM, so a bar is 1.4 s and 42 frames.

The break is made here, from single CC0 hits in the reference stems of the research page's held-out kits, through one room and a touch of tape. It reaches Breakbone as one stereo recording, and we know every right answer. The pad and bass come from HBA-2X9 and Subprint, in F sharp minor: untuned, the break's snare rings loudest on B, which is in none of the chords, and four semitones up on F sharp, which is in all of them.

The numbers on screen are measured from Live's recorded output, except "84 dB down", which is Breakbone's offline playback against the break itself. The rings in Blender stand out by how loud each lane is in Live over the four bars, on a 45 dB scale. The barrel, and the way rings lift out or change places, are drawings. The ghost notes, the hats and the room are turned up 9 dB where they play alone, so they can be heard under the voice. The relabelling is filmed on the break's last bar alone, where every label has room.

## Recut

Restore `Source/public/bb` from `~/Movies/HBA - Breakbone Walkthrough` to `film/public/bb`, with the fonts and `mark.svg` beside it, then run from `film/`:

```sh
npm ci
npx remotion studio src/bone.tsx --no-open
```

- [running_order.py](running_order.py) says where each chapter, line and take starts, and how loud it is. It writes `mix.wav`, `src/breakbone.json` and the captions. `HALVES` names the words where a line is cut in two, so that what it says lands on what happens. The mixing is shared with Backplane in [mixdown.py](../phase-weld/mixdown.py).
- [Breakbone.tsx](../src/Breakbone.tsx) is the picture, on what the walkthroughs share in [liveFilm.tsx](../src/liveFilm.tsx).
- [lines.json](lines.json) is the script. New words need a new read, which `phase-weld/align.py breakbone` cuts into cues.

`ENTRY=src/bone.tsx FILM=Breakbone node phase-weld/sheet.mjs <dir> <second ...>` renders single frames for review. The final render is [Backplane's](../backplane/README.md), with `src/bone.tsx Breakbone`.

## Rebuild

This needs Breakbone installed, and `template.als` in the work folder: a Live set saved with nothing but Breakbone on a MIDI track.

1. `bones.py` makes the break, its last bar and the music. `bone_sets.py` writes the Live sets, through Phase Weld's [live_set.py](../phase-weld/live_set.py).
2. Record with the [Ableton capture tools](../../.claude/skills/hba-product-media/references/live-control.md). The plug-in's window hides whenever Live loses focus, so bring Live to the front between the wrench click and the recording. Breakbone separates the break again each time a set opens, so give it five seconds.
3. `reels.py` cuts the takes from bar 1 and paints out the sharing badges.
4. `weigh.py` reads the numbers and the rings from the `meter` take, once it has taken out the few parts in a million by which Live's sound card and the recorder's clock differ.
5. `Blender -b -P breakbone/spine.py -- <shot> <dir>` and `FILM=breakbone OUT=bb phase-weld/plates.sh <shot>`.
