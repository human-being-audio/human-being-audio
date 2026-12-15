# Blind Corner · Field Guides 05–08

Start at `/learn#blind-corner`. Drop A lands at 0:44.8 and Drop B at 2:03.2. The browser needs no plug-ins. [The four lessons](../../../web/lib/blind-corner.ts) and [player](../../../web/app/learn/blind-corner/studio.tsx) use the finished media in `web/public/learn/blind-corner`.

- Change titles, steps, tests for coding agents, pair choices and bar markers in the lessons. The three web takes correspond to x, y and z in the score. A blind pair uses zero-based indices. Each trial draws a random bit when the listener starts it. X shares the exact buffer and playback clock of A or B. The setting switches use a 16 ms gain ramp. Mono sums to one channel at the bus. The isolated takes for 05–07 are practice material.
- Change [the score](score/README.md) to write a different part or change a patch, [the Live projects](live/README.md) to edit device, clip and automation mappings, or [the Blender scenes](blender/README.md) to change the physical models. Rebuild in that order. The score renderer invokes the native HBA engines. The MIDI Set approximates the mix in Live. Use the printed stems for a sample-exact premaster.
- Change [cuts.json](cuts.json) and [BlindCorner.tsx](../../src/BlindCorner.tsx) for film copy, edit and composition. Each film runs 10 four-bar shots at 30 fps. Two shots introduce a part, three compare the same four bars with no narration, two visit a real gallery detail and the Live arrangement, two play the chosen mix uninterrupted and one sets an exercise. The gallery shows the control in context. It can be a different patch. The three waveform rows measure the actual comparison audio.
- The master transport uses RMS across 960 equal windows. Update the English section descriptions in `track.vtt` when moving locators. Keep the uncut song, the eight-bar exports and the captions on the same clock. The stereo web song uses FFmpeg with Apple's AAC encoder and a measured 0.65 dB input trim. The publish step decodes it and checks the true peak.

## Reopen the edit

On the studio Mac, use the [film environment](../README.md) and run from `film/`. Copy into a fresh checkout so local takes are preserved. The private archive includes the selected Lily takes, the four finished plates, raw music exports, Live inputs and the cropped Arrangement view captured from the supplied MIDI Set. Do not publish the studio device templates. To generate a different screen capture, open the new MIDI Set in Live, hide the browser and mixer from the crop and save the Arrangement alone as `build/learn/track/arrangement.png`.

```sh
archive="$HOME/Movies/HBA - Blind Corner/Source"
mkdir -p build/learn public
cp -R "$archive/track" build/learn/
cp -R "$archive/voice" public/track
cp "$HOME/Movies/HBA - Catalogue 2026-12-14/Learn/Live/session.zip" build/learn/track/live/session.zip
.venv/bin/python learn/track/direct.py prepare 05 06 07 08
.venv/bin/python learn/track/direct.py deliver 05 06 07 08
.venv/bin/python learn/track/direct.py publish
```

`prepare` makes the narration mix, graphics and English captions. `deliver` renders the four masters and site encodes, checking size and full decode. `publish` only writes the web audio and ZIPs to the local checkout. It does not contact the site. Preview one prepared composition with `npx remotion studio src/BlindCorner.tsx` after the plate and Live capture have been copied by `deliver`.

The separate `record 05` job calls ElevenLabs for five new lines and refuses to replace a take. Move the chapter's old MP3s to a safe folder first. A new recording costs speech credits. Ordinary editing and delivery reuse the existing audio.

## Checks

Run `npm run lint` and `npm test` in both film and web. From film, run `.venv/bin/python -m unittest discover -s learn/track` and repeat for each of the three production subdirectories. The website tests verify clip lengths, captions, source references and sitemap entries. The browser suite covers seeking, isolated and full-mix playback, blind scoring, switching players and mobile layouts.
