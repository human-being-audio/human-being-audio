# Learn diagrams

The four scenes are built from geometry in Blender 5.2.2 LTS. Run the Learn audio renderer first. It writes the 48 kHz PCM examples, the Cutline velocities and the isolated Lumenverb returns under `film/build/learn/audio`. Each section spans four bars at 1200/7 BPM, 42 frames per bar.

From `film/` on a Metal-capable Mac with Blender, FFmpeg and ffprobe on hand, use the command for the part you want to change. Set `BLENDER` to override the default macOS executable. Blender supplies NumPy for rendering. Use the audio Python environment for tests.

```sh
python3 -m unittest discover -s learn/blender
./learn/blender/render.sh                         # all 12 clips
./learn/blender/render.sh pole-field abc          # one lesson
./learn/blender/render.sh lumenverb bc 53 84 162   # individual zero-based preview frames
```

Clips land at `build/learn/blender/<slug>/{a,b,c}.mp4`. The renderer streams one temporary frame at a time and decodes each MP4 to check its 168 frames and colour tags before replacing that plate. Each clip is silent, 1920 × 1080, 30 fps, limited-range Rec. 709 H.264. Place type in the upper and lower 200 pixels.

## What the geometry means

- **Pole Field** shows low to high frequencies from left to right. The 48 columns measure the output around integer multiples of G1, from 49 Hz to about 2.35 kHz. The pink contour follows nearby spectral peaks. It includes the sound of the source and the filter together. It uses a common level scale across A, B and C.
- **Tract Form** rebuilds two cycles from measured harmonic amplitudes. The lower silver string displays harmonics 1–3 and the teal one displays 4–16. Phase is held fixed so the shapes can be compared without strobing. Each string has its own scale, shared across the three takes. The thinner lines retain the previous five frames.
- **Cutline** shows a bar of 16 steps. From top to bottom the rows are kick, snare, hat and ghost. Larger and brighter pads play louder. The white markers advance to the nearest video frame. The final fill starts at frame 147 of C.
- **Lumenverb** shows one bar of history moving from left to right. The newest sample of the envelope is on the left. White bars show the original dry example. The blue frames measure the isolated return. Both use stereo RMS per frame on a common logarithmic scale. Compare frame 84 in B and C to see whether a tail still fills the gap as the next chord arrives.

Edit the measurement rules in `measure.py`, geometry and camera paths in `diagrams.py`, and the lighting, materials and renderer settings in `stage.py`. The G1 frequency bands, crossover and drum lane order follow this score. Update them if you change the pitch, split or drum layout.

## Metal rendering

Run one copy of the script at a time. On Blender 5.2.2 three concurrent launches failed in Metal pipeline compilation before the first frame. Crash traces implicated the shader cache path and an invalid file URL. The underlying Blender issue remains unconfirmed. The batch command renders lessons sequentially and uses the generic Metal kernels to avoid requesting scene-specific compilation. Separate preview launches for each of the four scenes then completed successfully.
