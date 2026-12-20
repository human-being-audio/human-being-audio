"""Blender 5.2. The sixteen moving blocks carry an actual bar from the editor recording."""

import math
import os
from pathlib import Path

import bpy as b
import numpy as np
from mathutils import Vector

out = Path(os.environ["T"])
b.ops.wm.read_factory_settings(use_empty=True)
s = b.context.scene
s.render.engine = "CYCLES"
opt = b.context.preferences.addons["cycles"].preferences
opt.compute_device_type = "METAL"
opt.get_devices()
for d in opt.devices:
    d.use = d.type == "METAL"
s.cycles.device = "GPU"
s.cycles.samples = 7
s.cycles.use_denoising = True
s.cycles.max_bounces = 3
s.render.use_persistent_data = True
s.render.resolution_x = 1920
s.render.resolution_y = 1080
s.render.resolution_percentage = 100
s.render.fps = 30
s.render.image_settings.file_format = "PNG"
s.render.image_settings.compression = 12
s.frame_start = 1
s.frame_end = 336
s.render.filepath = "//machine/"
s.world = b.data.worlds.new("Stage")
s.world.color = (0.025, 0.03, 0.05)
s.view_settings.view_transform = "AgX"
s.view_settings.look = "AgX - Medium High Contrast"


def mat(name, col, m=0.6, r=0.3, light=0):
    a = b.data.materials.new(name)
    p = a.node_tree.nodes.get("Principled BSDF").inputs
    p["Base Color"].default_value = (*col, 1)
    p["Metallic"].default_value = m
    p["Roughness"].default_value = r
    if light:
        p["Emission Color"].default_value = (*col, 1)
        p["Emission Strength"].default_value = light
    return a


black = mat("Ceramic", (0.019, 0.024, 0.034), 0.55, 0.29)
soft = mat("Key", (0.047, 0.053, 0.066), 0.12, 0.38)
dark = mat("Matte", (0.005, 0.006, 0.009), 0.1, 0.48)
steel = mat("Steel", (0.32, 0.38, 0.44), 0.94, 0.24)
ink = mat("Enamel", (0.76, 0.85, 0.91), 0.2, 0.4, 0.22)
hot = mat("Transport", (1, 0.095, 0.009), 0.42, 0.24, 2.7)
copper = mat("Anodised", (0.88, 0.119, 0.017), 0.76, 0.24)


def box(name, x, y, z, w, h, t, ma, bevel=0.02, parent=None):
    b.ops.mesh.primitive_cube_add(size=1, location=(x, y, z))
    o = b.context.object
    o.name = name
    o.dimensions = (w, h, t)
    b.ops.object.transform_apply(location=False, rotation=False, scale=True)
    if bevel:
        q = o.modifiers.new("Edge", "BEVEL")
        q.width = bevel
        q.segments = 4
        q.harden_normals = True
    o.data.materials.append(ma)
    o.parent = parent
    return o


def write(label, x, y, z, size, ma=ink, parent=None):
    a = b.data.curves.new("Lettering", "FONT")
    a.body = label
    a.size = size
    a.align_x = "CENTER"
    a.align_y = "CENTER"
    a.extrude = 0.001
    o = b.data.objects.new(label, a)
    s.collection.objects.link(o)
    o.location = (x, y, z)
    a.materials.append(ma)
    o.parent = parent
    return o


def key(o, f, z):
    o.location.z = z
    o.keyframe_insert("location", frame=f)


box("Desk", 0, 0, -1.32, 55, 45, 0.5, dark)
box("Chassis", 0, 0, -0.65, 12.4, 6, 0.83, black, 0.18)
box("Bead", 0, 0, -0.26, 12.28, 5.91, 0.11, steel, 0.05)
box("Face", 0, 0, -0.15, 12.25, 5.88, 0.24, black, 0.095)
box("Channel", 0, 0.68, -0.02, 11.43, 3.06, 0.16, dark, 0.07)
for sign in (-1, 1):
    box("Rail", 5.89 * sign, 0, 0, 0.078, 4.7, 0.045, copper)
    for y in (-2.64, 2.64):
        x = sign * 5.83
        b.ops.mesh.primitive_cylinder_add(vertices=36, radius=0.095, depth=0.04, location=(x, y, 0))
        b.context.object.data.materials.append(steel)
        box("Slot", x, y, 0.022, 0.13, 0.025, 0.01, dark, 0.001).rotation_euler.z = y
write("L I V E C U T    /    R E D U X", -4.19, 2.53, 0.006, 0.207)
write("P E R F O R M A N C E    S L I C E R                                  0 3", 3.63, 2.53, 0.006, 0.132)
for n in range(40):
    box("Vent", (n - 20) * 0.073, 2.55, 0.002, 0.032, 0.23, 0.015, dark, 0.006)
wave = np.fromfile(out / "play/output.f32", dtype="f4").reshape(-1, 2)[:66976]
peaks = np.array([np.max(abs(a)) for a in np.array_split(wave, 256)])
for n in range(16):
    x = (n - 7.5) * 0.70
    o = box(f"Slice {n + 1:02}", x, 0.68, 0.16, 0.672, 2.81, 0.32, steel, 0.035)
    box("Inlay", 0, 0, 0.16, 0.659, 2.79, 0.042, black, 0.018, o)
    for j in range(16):
        v = (peaks[n * 16 + j] / max(peaks)) ** 0.7
        box(
            "Groove",
            (j - 7.5) * 0.04,
            0,
            0.195,
            0.029,
            0.024 + v * 2,
            0.035 + v * 0.15,
            ink if n % 4 != 0 else hot,
            0.007,
            o,
        )
    write(f"{n + 1:02}", 0, 1.18, 0.186, 0.128, ink, o)
    box("LED", 0, -1.24, 0.192, 0.45, 0.046, 0.022, hot if n % 4 == 0 else steel, 0.01, o)
    for f in range(1, 337, 2):
        at = (f - 1) / 41.86 * 16
        z = 0.165 + 0.46 * math.exp(-((((at - n + 8) % 16 - 8) / 1.15) ** 2))
        if f > 168:
            z += 0.38 * (0.5 + 0.5 * math.cos(n * 1.49 + f * 0.18))
        key(o, f, z)
for n, label in enumerate(["EIGHTH", "SIXTEENTH", "RATCHET", "REVERSE", "SHUFFLE", "HALF TIME", "STRETCH", "ANSWER"]):
    x = (n - 3.5) * 1.4
    o = box(label, x, -1.80, 0.14, 1.32, 1.24, 0.35, soft if n != 2 else copper, 0.085)
    write(label, 0, -0.22, 0.18, 0.143, ink, o)
    write("0" + str(n + 1), -0.4, 0.29, 0.18, 0.15, ink, o)
    ma = mat(
        label,
        [
            (0.02, 0.8, 0.68),
            (0.02, 0.8, 0.68),
            (1, 0.42, 0.03),
            (1, 0.055, 0.22),
            (0.018, 0.4, 1),
            (0.52, 0.19, 1),
            (0.52, 0.19, 1),
            (0.018, 0.4, 1),
        ][n],
        0.28,
        0.25,
        0.6,
    )
    box("Bar", 0.25, 0.30, 0.183, 0.41, 0.07, 0.02, ma, 0.009, o)
    for f in range(1, 337, 2):
        stroke = (f // 10) % 8 == n
        key(o, f, 0.03 if stroke else 0.15)
        a = ma.node_tree.nodes.get("Principled BSDF").inputs["Emission Strength"]
        a.default_value = 5 if stroke else 0.55
        a.keyframe_insert("default_value", frame=f)
for n in range(112):
    box("Index", (n - 55.5) * 0.099, -2.66, 0.002, 0.014, 0.13 if n % 7 == 0 else 0.055, 0.01, steel, 0.002)


def orient(o, at):
    o.rotation_euler = (Vector(at) - o.location).to_track_quat("-Z", "Y").to_euler()


def light(pos, hue, energy, w, h):
    b.ops.object.light_add(type="AREA", location=pos)
    o = b.context.object
    o.data.shape = "RECTANGLE"
    o.data.size = w
    o.data.size_y = h
    o.data.energy = energy
    o.data.color = hue
    orient(o, (0, 0, 0))


light((-4, 1, 6), (0.69, 0.81, 1), 470, 9, 1)
light((0, 6, 3), (0.79, 0.88, 1), 630, 9, 0.55)
light((7, -2, 2), (1, 0.20, 0.045), 620, 5, 0.75)
light((-7, -4, 2), (0.24, 0.58, 1), 350, 3, 0.34)
light((0, -4, 6), (1, 0.88, 0.78), 235, 6, 3)
b.ops.object.camera_add()
cam = b.context.object
s.camera = cam
cam.data.lens = 52
cam.data.dof.use_dof = True
cam.data.dof.aperture_fstop = 0.65
for f, pos, point in [
    (1, (-6, -3, 2.7), (-2.5, 0.48, 0.45)),
    (42, (-3, -4.6, 3.2), (-1, 0.2, 0.4)),
    (43, (3, -5, 2.4), (-0.65, -1.5, 0.2)),
    (84, (1, -6, 4), (-0.9, -1, 0.3)),
    (85, (-4, -9, 11), (-0.1, -0.3, 0.15)),
    (168, (0, -9, 16), (0, -0.3, 0.16)),
    (169, (6, 1, 3), (2, 0.7, 0.45)),
    (251, (-1, -4, 4), (-2, 0.34, 0.45)),
    (252, (3, -8, 13), (0, 0, 0.2)),
    (336, (-2, -9, 18), (0, 0, 0.25)),
]:
    cam.location = pos
    orient(cam, point)
    cam.data.dof.focus_distance = (Vector(pos) - Vector(point)).length
    cam.data.dof.keyframe_insert("focus_distance", frame=f)
    for path in ["location", "rotation_euler"]:
        cam.keyframe_insert(path, frame=f)
s.frame_set(125)
b.ops.wm.save_as_mainfile(filepath=str(out / "Splice.blend"), relative_remap=False)
