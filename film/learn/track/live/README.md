# Blind Corner in Ableton Live 12

Run from `film/` on the studio Mac after [the score renderer](../score/render.py) has written the complete song to `build/learn/track/music/`. Keep the full score with its mix gains, nine MIDI files, eight stereo 24-bit WAVs in `stems/` and `premaster.wav` together. The eight-bar preview has a different mix context.

```sh
.venv/bin/python -B -m unittest discover -s learn/track/live
.venv/bin/python -B learn/track/live/blind_corner.py
```

The script reads the installed Live 12 Suite template and stock EQ Eight, the [studio media tools](../../../../.claude/skills/hba-product-media/SKILL.md), the product presets and the studio’s generated demo snapshots. The `SNAPSHOTS` table names the exact takes under `~/.cache/hba-media/work/<slug>/`, where a renamed product’s folder can keep its former slug. The corresponding `preset2state-<slug>` tools must exist under `~/.cache/hba-media/bin/`. Keep those templates and tools when moving the source archive. Generation runs without launching Live.

The [archived recording](../../README.md#reprinting-the-original-audio) uses the old Tract Form engine. For the editable Set, run this script from the current checkout with a current Tract Form preset converter. The Sub track plays Black Satin from chapter 06 with Sub at 80% and Amp Release at 48 ms. The backbeat and hats use the current Strike Body factory settings. Use the printed stems for the exact drum sound from the recording. The device templates retain their capture names. The Set reads plug-in and return labels from `studio.json`.

The two project folders and these downloads are regenerated under `build/learn/track/live/`. Save any manual edits to a different project first.

| Archive | What to open |
| --- | --- |
| `session.zip` | From Scratch in Live 12 Standard or Suite. Nine MIDI tracks, two effects returns, EQ Eight and Peak Mantle on Main. See [From Scratch.txt](From%20Scratch.txt) for the eight required HBA VST3s and listening exercises. |
| `drop.zip` | Drop A, original bars 33–40 cut directly from the stem mix. Includes [instructions](Drop%20A.txt) and eight aligned FLACs ready for other DAWs. No plug-ins required. |
| `blind-corner-stems.zip` | Full-length [stem project](Stems.txt). Audio Only plays the premaster. Stems + Peak Mantle plays those same files through one bypassable VST3. |

When a plug-in is renamed, Live looks for it under the old identity and finds nothing. This gives the published `session.zip` the present names and keeps every note and setting. It needs none of the studio media:

```sh
uv run --project . --locked python learn/track/live/renew.py
```

## Changes and verification

Edit the [notes, patches, moves and throws](../score/score.py) first and render again. Change `SECTIONS` for locators and MIDI boundaries. Keep note tails inside their sections. Match revised mix decisions in `mix`, `HIGH_PASS`, `PAN` and the return levels. The editable MIDI rendition approximates the mix with Live controls. Drum shaping and reversed transitions are baked into the stems.

Generation checks VST3 class and preset IDs against the catalog, decodes the device state, checks automation references and reads back every note against the score. The two audio projects sum back to their respective windows of the premaster at sample precision. All audio references are project-relative. Only the named files enter each archive, so Live’s analysis files and saved backups stay local.

Before distribution, extract each ZIP into a fresh directory and open the Set in Live. Check Arrangement, the bar 33 and 89 entries, both returns, the two Subprint macros, the sub and Reese volume lanes and the Main chain. For the audio projects check the file manager for missing media and play each stem solo.
