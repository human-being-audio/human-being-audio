"""Use Blender with public/metal/hook.blend as the source of meshes, materials and lights."""

import sys
from pathlib import Path

import bpy
from mathutils import Quaternion, Vector

sys.path.insert(0, str(Path(__file__).parent))
from motion import FAMILIES, camera, form  # noqa: E402  # Blender -P omits script directory

root = Path(__file__).resolve().parents[1]
scene = bpy.context.scene
cam = scene.camera
prefs = bpy.context.preferences.addons["cycles"].preferences
prefs.compute_device_type = "METAL"
prefs.get_devices()
for device in prefs.devices:
    device.use = device.type == "METAL"
assert any(device.use for device in prefs.devices)
rings = [bpy.data.objects[f"Resonator {j:02}"] for j in range(73)]
scene.render.resolution_percentage = 75
scene.render.use_persistent_data = True
scene.cycles.samples = 15
scene.render.use_motion_blur = False
scene.render.image_settings.compression = 12
cam.data.lens = 53
cam.data.dof.aperture_fstop = 3.4
for obj in [*rings, cam, cam.data]:
    obj.animation_data_clear()
palette = {
    "pulse": (1, 0.07, 0.006),
    "orbit": (0.055, 0.54, 1),
    "fold": (0.015, 1, 0.62),
    "bloom": (0.01, 0.59, 1),
    "flare": (1, 0.045, 0.315),
    "drift": (0.51, 0.11, 1),
}
family, *samples = sys.argv[sys.argv.index("--") + 1 :]
assert family in FAMILIES
for f in range(168):
    for i, o in enumerate(rings):
        loc, rot, scale, power = form(family, f, i)
        o.location = loc
        o.rotation_euler = rot
        o.scale = scale
        o.color = (*(c * power for c in palette[family]), 1)
        for p in ("location", "rotation_euler", "scale", "color"):
            o.keyframe_insert(data_path=p, frame=f + 1)
    eye, center, roll, focus = camera(family, f)
    cam.location = eye
    q = (Vector(center) - Vector(eye)).to_track_quat("-Z", "Y") @ Quaternion((0, 0, 1), roll)
    if q.dot(cam.rotation_quaternion) < 0:
        q.negate()
    cam.rotation_quaternion = q
    cam.data.dof.focus_distance = focus
    cam.data.dof.keyframe_insert(data_path="focus_distance", frame=f + 1)
    for p in ("location", "rotation_quaternion"):
        cam.keyframe_insert(data_path=p, frame=f + 1)
scene.frame_set(1)
dest = root / "public/sessions"
if not samples:
    scene.render.filepath = "//frames/" + family + "-####"
    bpy.ops.wm.save_as_mainfile(filepath=str(dest / (family + ".blend")), compress=True)
for f in map(int, samples) if samples else range(168):
    scene.frame_set(f + 1)
    scene.render.filepath = str(root / "build/forms" / f"{family}-{f:04}.png")
    bpy.ops.render.render(write_still=True)
