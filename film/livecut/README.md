# Livecut Redux 3.0 · One break, eight pads

64 bars at 172 BPM, 30 fps, 48 kHz. The raw drum track and the moving editor come from the same run of the shipping processor in the offscreen studio harness. The harness plays the studio's synthetic break. The bass and keys are original Subprint and HBA-2X9 parts. The 3D instrument is an illustration. Its 16 moving pieces carry 256 peak measurements from a bar of the input.

## Recut from the archive

From the repository root on the production Mac, restore the source media once. Work with the pinned Remotion packages in this repository.

```sh
export V="$HOME/Movies/HBA - Livecut Redux 3.0"
cp -R "$V/Source/public/." film/public/
cd film
npm ci
npm run dev
```

Choose **Livecut3** for the film and **LivecutPoster** for the cover. In [Livecut.tsx](../src/Livecut.tsx), the first number of each shot is its zero-based bar, and the last three numbers select the left, top and width in the 1280 × 800 editor. [lines.json](lines.json) places each line of narration by bar. After a timing change, run `uv run --locked python livecut/score.py`. This regenerates the mix, stems and captions from the archived prints without calling a service.

Use `npx remotion render Livecut3 build/review.mp4` for a quick review. For delivery, set V to a fresh output folder and T to an empty temporary folder with no spaces in its path. Run `bash livecut/finish.sh` from film. It replaces the Livecut site player files and writes the two masters, cover and captions to V. Check the chapters and duration in web/lib/media.ts after recutting. The historical 56-second series composition remains available for comparison.

## Rebuild the performance

From a clean checkout of the film revision on macOS with Blender 5.2 LTS, Metal, Ninja, FFmpeg, cwebp and uv. Keep the archived narration in place. Set T and V as above. Use about 16 GB of free temporary space.

```sh
cd products/livecut-redux
cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build --preset dev --target lc-ui-snapshot
cd ../../film
cmake -S series/effects -B build/effects -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/effects --target perform
uv run --locked python livecut/capture.py
uv run --locked python livecut/score.py --synth
uv run --locked python livecut/score.py
/Applications/Blender.app/Contents/MacOS/Blender -b -P livecut/machine.py -a
bash livecut/finish.sh
```

The capture script uses the existing Ninja compile and link commands to build a temporary copy of the harness with an audio tap. It never edits the installed plug-in. Each script uses 60 editor ticks per second, including the 30 startup ticks. The first four bars warm the buffer. Keep the cadence check when changing the harness. The bar selection in the export shot shows where to drag. No DAW gestures are simulated.

## The drum mix

The backing fades by 2.79 seconds and comes back at 72.56. The drums stay at a fixed gain under the narrator. Each paragraph in [lines.json](lines.json) gets its own start bar. The stereo stems are `break.wav`, `harmony.wav` and `voice.wav`. Run `uv run --locked python -m unittest livecut.test_mix` after scoring to check the silent backing, exposed fills and steady drum level.

Lily reads the script in one ElevenLabs v4 take. The score splits it at the timed paragraph breaks in `read.json`. For new words, archive `public/lc3/read.wav` and `read.json` together, set ELEVENLABS_API_KEY in the shell and run `uv run --locked python livecut/voiceover.py`. This spends speech credits. Run the score again and listen at each edit for cut consonants or breaths. Keep the original take for timing-only edits.

Production references include [Blender animation rendering](https://docs.blender.org/manual/en/latest/render/output/animation.html), [Remotion Video](https://www.remotion.dev/docs/media/video), [Remotion render](https://www.remotion.dev/docs/cli/render) and [ElevenLabs speech with timing](https://elevenlabs.io/docs/api-reference/text-to-speech/convert-with-timestamps).
