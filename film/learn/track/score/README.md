# Blind Corner

An original F minor session for the four production lessons. 128 bars of 4/4 at 1200/7 BPM, 350 ms per quarter, 179.2 seconds. All sounds come from the repository's product engines. The stretch edits use recorded Strike Body and Sendust audio.

## Render

For the published performance, [use the pinned studio revision](../../README.md#reprinting-the-original-audio) with its Tract Form 3 and Strike Body presets. The editable Live Set is built separately in the current checkout.

From `film/`, use the Python environment in [the film setup](../../../README.md) and the three C++ hosts in [the listening studies](../../audio/README.md).

```sh
cmake -S learn/audio -B build/learn/audio/bin -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/learn/audio/bin --parallel 4 --target print-instrument perform insert
.venv/bin/python -m unittest discover -s learn/track/score
.venv/bin/python learn/track/score/render.py
```

The full run regenerates `build/learn/track/music/`. Append `--preview` for a quick separate bounce of bars 33–40 in `preview/`. The preview starts its synths, effects and gain staging fresh. Always cut final excerpts from the full pass.

- `stems/` contains eight stereo 24-bit WAVs at 48 kHz. Place all at sample zero and sum at unity to reproduce `premaster.wav`. The render verifies every sample after decoding. `master.wav` adds Peak Mantle and a true-peak trim.
- `score.json` gives nine instrument parts and three effects. Patches are filenames under `products/<product>/presets/` with the extension omitted. Apply `changes` to each patch's parameter object. Notes list start and length in quarter beats from zero, MIDI pitch and velocity. Lanes contain absolute beat and normalised value pairs. Gains are linear fader levels including premix trim. Filters, ducking, hit envelopes, panning and return edits are in `render.py`.
- `midi/` contains one full-length format-0 clip per part. At the original tempo, each of the 16,800 ticks per beat is one sample. Patch settings, automation and signal routing are separate from the notes.
- `comparisons/` contains eight-bar full mixes, `isolated/` the corresponding focused parts for 05–07. Switch at the same sample position. Each trio is loudness matched independently with shared extra attenuation where necessary to keep peaks below −1 dBTP. `manifest.json` records hashes, measured levels and the bass mono check.

## Change the arrangement

Edit `drums`, `ROLL`, `CUT`, `CALLS` and `CHORDS` in `score.py`. The code counts bars from zero. In a DAW the cues are 1 intro, 17 hook, 25 build, 33 first drop, 49 switch, 65 breakdown, 81 build, 89 second drop, 105 turnaround and 113 outro. The second drop moves the Reese up an octave in the gaps and leaves longer spaces in the hook.

| Lesson | X | Y | Z |
| --- | --- | --- | --- |
| 05, bars 33–40 | Straight kit | Hats and ghosts on steps 2, 4, 6, … counted from one move 15 ms late | Straight kit 30 ms late against unchanged backing |
| 06, bars 33–40 | Full Subprint and Tract Form | 125 Hz high-pass on Subprint | 360 Hz high-pass on Subprint |
| 07, bars 33–40 | Dry HBA-2X9 | Every stab to Sendust | Last stab each bar to Sendust and a reversed reply |
| 08, bars 85–92 | Bypass | Peak Mantle +18 dB input, +12 dB clip drive, 75% depth | Released master, +8.5 dB input, +2.2 dB clip drive, 20% depth |

The record uses Y, Y, Z, Z respectively. Both high-passes in 06 are fourth-order Butterworth filters. The sub is mono. The check uses a common 90 Hz low-pass on the Reese alone and on the two bass parts before loudness matching. Compare stereo RMS with the RMS of (L + R) / 2.

The wet Sendust send in 07 opens for 0.72 beats. Spring Dub Chamber has a dotted quarter base and the Dotted pattern places the first head at 75% of that base, nominally 393.75 ms. On alternate bars a half-beat of tape is reversed, swapped left to right and stretched over beat four. The separate FX stem carries Lumenverb on the pad and selected snare hits, plus reversed snare lifts.
