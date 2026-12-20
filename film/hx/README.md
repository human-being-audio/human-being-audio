# HBA-3X12 · Three clocks. One note.

88 seconds at 120 BPM, 30 fps, 48 kHz stereo. Night Ferry is the bass, Triptych plays the chords, Fire Escape plays four notes against seven velocity steps, and Call Sign plays the lead. Kick Stencil and Strike Body supply the drums. The backing fades out by 3 seconds and comes back at 68. The two fixed pins and three twisted ribbons in Blender illustrate Night Ferry's two centred harmonics and the 2, 5 and 8 beats per bar above them.

## Edit a copy

From the repository root, restore the local source archive and use the locked dependencies.

```sh
cp -R "$HOME/Movies/HBA - HBA-3X12/Source/public/." film/public/
cd film
npm ci
npm run dev
```

Choose **HBA-3X12** or **HarmonicsPoster**. [Harmonics.tsx](../src/Harmonics.tsx) sets the shots, poster and end card. Each shot starts on a zero-based bar and ends with the left, top and width of a crop in the editor's 1280 × 800 coordinates. The fourth field of a section skips frames at the head of its take. [Performance.tsx](../src/Performance.tsx) moves the crop and draws the beat ruler for both films.

Move narration by changing the bars in [lines.json](lines.json). Run `uv run --locked python hx/score.py` to regenerate stems, mix and captions. Run `uv run --locked python -m unittest hx.test_mix` to check the musical breaks and stem sum. Listen through each speech cut. For a script rewrite only, archive both public/hx/read files first. With ELEVENLABS_API_KEY set, `uv run --locked python livecut/voiceover.py hx` spends credits on a new continuous Lily read with character timing. Keep the printed stem and timing JSON together.

For a master, set V to a new delivery directory and T to a dedicated empty work directory without spaces. From film, `bash livecut/finish.sh hx` renders both versions, the thumbnail and subtitles, and replaces the site's HBA-3X12 poster, captions and two encodes. Use FFmpeg, cwebp and the pinned Remotion CLI. The site reads the chapter times and duration from web/lib/media.ts. Its catalogue card uses a separate, untitled editor still.

## Rebuild source media

Use the production Mac with Ninja, uv, Blender 5.2 and Metal. Keep the archived narration, fonts and studio mark. From the repository root with T and V set as above, allow 16 GB of temporary space.

```sh
mkdir -p "$T" "$V"
cd products/hba-3x12
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev --target hx-ui-snapshot
cd ../../film
cmake -S music -B music/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build music/build --target perform
uv run --locked python hx/capture.py
bash hx/gallery.sh
uv run --locked python hx/score.py --drums
uv run --locked python hx/score.py
/Applications/Blender.app/Contents/MacOS/Blender -b --python-exit-code 1 -P hx/clock.py -a
bash livecut/finish.sh hx
```

[Capture](capture.py) compiles a temporary copy of the offscreen editor harness. It skips 30 startup ticks, feeds the scored keys to the real engine and records exactly 800 samples per tick. Each picture follows the corresponding pair of ticks. The unprocessed stereo takes are float32 files. [Gallery](gallery.sh) uses the unmodified editor. [Clock](clock.py) writes Night Ferry.blend and a PNG sequence. The crossing positions follow the beatPhase equation in products/hba-3x12/core/include/hx/spectrum.h at the opening preset's 28% Shear. Render edits to the archived scene into T/machine with its original numbering.

See [Remotion Video](https://www.remotion.dev/docs/media/video), [Blender animation output](https://docs.blender.org/manual/en/latest/render/output/animation.html) and [ElevenLabs timing](https://elevenlabs.io/docs/api-reference/text-to-speech/convert-with-timestamps).
