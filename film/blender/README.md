# The kinetic sculpture

Seventy-three turned metal rings act like the samples of a travelling wave. Their radii breathe on the quarter notes, their axes curl around the optical centre, and the orange emitters travel through their inner and outer grooves. Each ring is an instance of one mesh with a radial scale cut into its face. Eight reflecting softboxes, a moving physical camera, lens focus and a highlight bloom pass make the finished plates.

The beats are procedural at 10.5 frames each, four beats to a bar. The shapes follow the score's tempo. They do not plot measured audio.

| Shot | Length at 30 fps | Camera |
| --- | ---: | --- |
| hook | 168 frames | 60 mm macro pulling back to reveal the waveform |
| rise | 168 frames | 60 mm travelling along the rim into shallow focus |
| drop | 168 frames | 60 mm sweeping around to reveal both ends |
| tunnel | 84 frames | 21 mm accelerating through the bore and exiting into black |
| thumb | One UHD PNG | Hook at zero-based frame 70, rendered at 96 samples |

## Regeneration

Use Blender 5.2.2 LTS on a Metal-capable Mac with Python 3, FFmpeg with libx264, and ffprobe. Allow about 7 GB for intermediate PNGs. The first run can take a few minutes to compile Cycles Metal shaders. The script starts a new factory-default background process per shot. It leaves the desktop and preferences alone.

From the film directory, choose one of these commands.

```sh
./blender/render.sh                          # all plates, scene files and thumbnail
./blender/render.sh tunnel drop              # two complete shots
./blender/render.sh hook,0,42,83,167         # individual test frames in blender/build
./blender/render.sh hook,scene               # only rebuild the editable Blender scene
./blender/render.sh thumb                    # thumbnail background alone
(cd blender && python3 -m unittest test_shots)
```

Set `BLENDER` to the binary path to override the macOS application location. Regenerating a full shot replaces its local scene and MP4. Save personal edits under a different filename first.

- Edit camera paths and pulse timing in `shots.py`. The test checks timing, camera motion and physical clearance between discs.
- Change the profile, finish, emission colour, lens and lighting in `studio.py`. The scene builder bakes object transforms, emitter colour, focus and camera orientation into regular Blender keyframes. Blender frame 1 corresponds to frame 0 in the edit.
- Open the generated `public/metal/<shot>.blend` for manual changes. Rendered viewport mode shows the reflections. Rendering from Blender's UI writes numbered PNGs under `frames/` beside that file. No external textures or linked libraries are required.
- `render.sh` encodes plates from `blender/build/` at 2560 × 1440, progressive H.264, CRF 12, 30 fps, Rec. 709, without audio. It decodes the output to count frames before installing the clip in `public/metal/`. The MP4s and the 3840 × 2160 `thumb.png` are the files used by the edit.

The animation is deterministic. Blender writes timestamps into PNGs and Cycles can round colours differently on isolated frames. On the production Mac the last repeat render of hook frame 83 matched 99.30% of RGB samples exactly. All but one sample were within 1/255, with that single sample differing by 2/255.

The closed mesh uses inward-facing normals and two-sided Cycles materials. This preserves the reflections in the production render. For export to an engine with backface culling, duplicate the mesh and recalculate its normals outside first.
