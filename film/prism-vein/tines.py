import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

bpy.ops.wm.read_factory_settings(use_empty=True)
s = bpy.context.scene
s.render.engine = "BLENDER_EEVEE"
s.eevee.taa_render_samples = 8
s.render.resolution_x = 1920
s.render.resolution_y = 1080
s.render.resolution_percentage = 100
s.render.image_settings.file_format = "PNG"
s.render.image_settings.compression = 10
s.render.fps = 30
s.frame_start = 1
s.frame_end = 288
s.world = bpy.data.worlds.new("Ink")
s.world.color = (0.004, 0.009, 0.017)
s.view_settings.view_transform = "AgX"
s.view_settings.look = "AgX - Medium High Contrast"
base = Path(sys.argv[sys.argv.index("--") + 1]).resolve()
base.mkdir(parents=True, exist_ok=True)


def mat(name, c, metal=0.7, rough=0.27, glow=0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"].inputs
    p["Base Color"].default_value = (*c, 1)
    p["Metallic"].default_value = metal
    p["Roughness"].default_value = rough
    p["Emission Color"].default_value = (*c, 1)
    p["Emission Strength"].default_value = glow
    return m


def box(name, pos, dims, m, r=0.025):
    bpy.ops.mesh.primitive_cube_add(size=1, location=pos)
    a = bpy.context.object
    a.name = name
    a.dimensions = dims
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    a.data.materials.append(m)
    if r:
        b = a.modifiers.new("Edge", "BEVEL")
        b.width = r
        b.segments = 4
        a.modifiers.new("Normals", "WEIGHTED_NORMAL")
    return a


def light(loc, aim, col, power, wide, high):
    bpy.ops.object.light_add(type="AREA", location=loc)
    a = bpy.context.object
    a.rotation_euler = (Vector(aim) - a.location).to_track_quat("-Z", "Y").to_euler()
    a.data.energy = power
    a.data.color = col
    a.data.shape = "RECTANGLE"
    a.data.size = wide
    a.data.size_y = high


black = mat("Basalt", (0.011, 0.016, 0.028), 0.5, 0.34)
nickel = mat("Brushed palladium", (0.44, 0.53, 0.56), 0.92, 0.18)
gold = mat("Brass", (0.87, 0.45, 0.14), 0.91, 0.21)
box("Stage", (0, 0, -0.42), (160, 160, 0.3), black)
env = np.load(Path(sys.argv[sys.argv.index("--") + 2]) / "hits.npy")
for j, (note, h, c) in enumerate(
    [("F", 3.3, (0.01, 0.66, 0.86)), ("Ab", 2.8, (0.08, 0.31, 1.0)), ("C", 2.3, (1, 0.4, 0.067))]
):
    x0 = (j - 1) * 2.6
    shell = mat(note, c, 0.77, 0.235)
    edge = mat(note + " light", c, 0.26, 0.22, 1.9)
    box("Rail", (x0, 0, -0.125), (2.53, 1.48, 0.31), black, 0.09)
    box("Inlay", (x0, -0.71, -0.10), (2.18, 0.04, 0.016), edge, 0.007)
    for n in range(10):
        x = x0 + (n - 4.5) * 0.235
        z = h / (1 + n * 0.47) ** 0.67
        box("Socket", (x, 0, 0.055), (0.22, 0.63, 0.14), nickel, 0.023)
        box("Felt", (x, 0, 0.13), (0.174, 0.45, 0.12), black, 0.015)
        bpy.ops.object.empty_add(type="PLAIN_AXES", location=(x, 0, 0.12))
        pivot = bpy.context.object
        for a in [
            box(note + str(n), (0, 0, z / 2), (0.15, 0.32, z), shell, 0.026),
            box("Cap", (0, 0, z), (0.146, 0.31, 0.038), nickel, 0.012),
            box("Edge", (0, -0.159, z * 0.54), (0.024, 0.012, z * 0.88), edge, 0.005),
            box("Tip", (0, -0.005, z - 0.085), (0.155, 0.33, 0.038), gold, 0.006),
        ]:
            a.parent = pivot
        for f in range(288):
            v = env[f % 192]
            pivot.rotation_euler[0] = 0.07 * math.sin(f * (1.01 + 0.1 * n) + j * 2) * v
            pivot.keyframe_insert(data_path="rotation_euler", frame=f + 1)
        box("Index", (x, -0.52, 0.035), (0.02, 0.18 if n % 3 == 0 else 0.08, 0.01), gold, 0.004)
    for dx in (-1.13, 1.13):
        bpy.ops.mesh.primitive_cylinder_add(vertices=40, radius=0.064, depth=0.025, location=(x0 + dx, 0.52, 0.035))
        bpy.context.object.data.materials.append(gold)
light((1, -3, 6), (0, 0, 1), (0.76, 0.92, 1), 650, 8, 1)
light((-5, 1, 4), (0, 0, 1), (0.17, 0.77, 1), 800, 2, 5)
light((5, 2, 3), (1, 0, 1), (1, 0.57, 0.28), 600, 2, 4)
light((1, -6, 1), (0, 0, 2), (0.3, 0.4, 0.64), 210, 5, 0.4)
bpy.ops.object.camera_add()
cam = bpy.context.object
s.camera = cam
for frame, pos, focus, lens in [
    (1, (-5, -9, 5), (-0.5, 0, 1.25), 44),
    (144, (-1, -10.5, 4.2), (0, 0, 1.35), 46),
    (145, (-5, -4, 3), (-2, 0, 1.66), 48),
    (288, (1, -5, 2.4), (0.1, 0, 1.27), 49),
]:
    cam.location = pos
    cam.rotation_euler = (Vector(focus) - cam.location).to_track_quat("-Z", "Y").to_euler()
    cam.data.lens = lens
    cam.data.keyframe_insert(data_path="lens", frame=frame)
    for k in ["location", "rotation_euler"]:
        cam.keyframe_insert(data_path=k, frame=frame)
s.render.filepath = str(base / "plates/tine")
bpy.ops.wm.save_as_mainfile(filepath=str(base / "Resonance.blend"))
