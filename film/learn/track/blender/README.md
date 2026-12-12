# Blind Corner • four Blender plates

Run these commands from `film/` with Blender 5.2.2 on macOS Metal, Python 3 and FFmpeg including ffprobe and libx264. Set `BLENDER` to override the executable in `/Applications/Blender.app`.

```sh
python3 learn/track/score/score.py
python3 -m unittest discover -s learn/track/blender
./learn/track/blender/render.sh
```

The first command generates the score and MIDI. The renderer reads only `build/learn/track/music/score.json`. It builds physical scenes with the shared `learn/blender/stage.py` Cycles studio. Run one Blender process at a time. No network, DAW, external models or audio files are required.

For a faster review, run `./learn/track/blender/render.sh 08 0 167 168 335` for four zero-based PNGs or `./learn/track/blender/render.sh 08` to rebuild one movie. Outputs land under `build/learn/track/blender/`. The script streams PNGs through one temporary image and replaces a finished plate only after ffprobe decodes its full 336 frames.

Each silent plate spans eight bars at 1200/7 BPM in 4/4. Each bar takes 42 frames at 30 fps. The 1920 × 1080 H.264 CRF 12 movies use Rec.709 and a keyframe interval of at most one bar. Leave the upper 200 px and lower 190 px for type in the edit.

| Plate | Reading the image |
| --- | --- |
| 05 | Each hand takes a bar to move clockwise around sixteen divisions. The three dials show kick, snare and tops. A lit pad’s angle includes the recorded timing offset. Its brightness follows velocity. Coincident tops share their strongest hit. |
| 06 | The white core follows Tract Form’s gate. The two coloured ribbon bundles represent Lineage’s detuned voice. Their radius and winding respond to MIDI velocity and pitch with eased release. The geometry illustrates the separate musical roles. |
| 07 | The top row carries the dry hook. Four violet rows show first-pass Remanence head arrivals for the selected sends. The patch uses a 525 ms base multiplied by 0.75, 1.5, 2.25 and 3. The amber marks show the slowed, reversed reply on beat four of every second bar. Feedback and room tails are audible beyond the plotted events. |
| 08 | Sixteen groups of eight columns map the 128 bars. The six rows show kick, snare, tops, sub, Reese and keys from back to front. Height represents summed MIDI gate duration weighted by velocity, scaled within each stem. The white cursor traverses bars 85–92. It enters the second drop on frame 168. |

Plates 05–07 follow bars 33–40. Each depicts the chosen production take. Use separate comparison graphics for the alternate mixes. Edit `kinetics.py` for timing and note mapping and `sculpture.py` for materials, camera and geometry. Changing the delay patch or print timing also requires updating the head intervals, levels and print marks in those files.
