"""Blender 5.2. Night Ferry, one revolution of the three bezels per bar."""

import os
from math import cos, sin, tau
from pathlib import Path

import bpy as b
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
s.cycles.denoising_use_gpu = False
s.cycles.denoising_quality = "FAST"
s.cycles.samples = 5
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
s.frame_end = 420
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


gold = mat("Champagne", (0.85, 0.5, 0.22), 0.96, 0.21)
chrome = mat("Rhodium", (0.76, 0.82, 0.92), 0.97, 0.16)
ruby = mat("Jewel", (0.9, 0.035, 0.015), 0.45, 0.17, 1.4)
opal = mat("Porcelain", (0.77, 0.93, 1), 0.15, 0.16, 1.6)


def disc(name, r, z, height, material, bevel=0.018, x=0, y=0, parent=None):
    b.ops.mesh.primitive_cylinder_add(
        vertices=192 if r > 1 else 64, radius=r, depth=height, location=(x, y, z - height / 2)
    )
    o = b.context.object
    o.name = name
    o.data.materials.append(material)
    o.parent = parent
    q = o.modifiers.new("Chamfer", "BEVEL")
    q.width = bevel
    q.segments = 4
    q.harden_normals = True
    return o


def wire(name, points, radius, material, parent=None, loop=True):
    path = b.data.curves.new(name, "CURVE")
    path.dimensions = "3D"
    path.bevel_depth = radius
    path.bevel_resolution = 1
    poly = path.splines.new("POLY")
    poly.points.add(len(points) - 1)
    for pt, xyz in zip(poly.points, points, strict=True):
        pt.co = (*xyz, 1)
    poly.use_cyclic_u = loop
    o = b.data.objects.new(name, path)
    s.collection.objects.link(o)
    o.parent = parent
    path.materials.append(material)


def polar(r, theta, z):
    return (r * sin(theta), r * cos(theta), z)


def ring(r, z, width, material):
    wire("Bezel", [polar(r, k * tau / 384, z) for k in range(384)], width, material)


def graduations(r, z, count, major, material):
    # One mesh keeps the full engraved scale inexpensive to render.
    verts = []
    faces = []
    for j in range(count):
        length = 0.13 if j % major == 0 else 0.052
        half = 0.015 if j % major == 0 else 0.006
        start = len(verts)
        for h in [z, z + 0.018]:
            for d, sign in [(r, 1), (r, -1), (r - length, -1), (r - length, 1)]:
                verts.append(polar(d, j * tau / count + sign * half / r, h))
        faces.extend([(start + 4, start + 5, start + 6, start + 7)])
        for i in range(4):
            nxt = (i + 1) % 4
            faces.append((start + i, start + nxt, start + 4 + nxt, start + 4 + i))
    a = b.data.meshes.new("Divisions")
    a.from_pydata(verts, [], faces)
    a.materials.append(material)
    o = b.data.objects.new("Scale", a)
    s.collection.objects.link(o)


disc("Slate", 30, -0.75, 0.25, dark)
disc("Hull", 4.83, -0.11, 0.64, steel, 0.1)
disc("Shoulder", 4.78, 0, 0.24, black, 0.08)
for r, z, w, m in [
    (4.68, -0.19, 0.15, chrome),
    (4.72, -0.4, 0.1, steel),
    (4.7, 0.01, 0.047, gold),
    (4.61, 0.01, 0.032, chrome),
    (4.1, 0.027, 0.036, steel),
]:
    ring(r, z, w, m)
graduations(4.54, 0.002, 240, 5, ink)
for j in range(12):
    angle = tau * j / 12
    o = write(f"{j + 1:02}", *polar(4.285, angle, 0.009), 0.154, ink)
    o.rotation_euler.z = -angle

for layer, (rate, colour) in enumerate([(8, (0.018, 0.78, 0.78)), (5, (1, 0.69, 0.27)), (2, (1, 0.26, 0.058))]):
    r = 3.58 - layer * 0.995
    z = 0.078 + layer * 0.11
    glow = mat(f"{rate} pulses", colour, 0.38, 0.24, 2.5)
    anodised = mat(f"Alloy {rate}", colour, 0.83, 0.21, 0.035)
    disc("Recess", r + 0.46, z - 0.025, 0.106, steel)
    disc("Enamel", r + 0.424, z, 0.08, black)
    ring(r + 0.4, z, 0.013, anodised)
    ring(r - 0.41, z, 0.019, chrome)
    ring(r - 0.374, z, 0.008, glow)
    graduations(r + 0.371, z + 0.002, rate * 24, 6, steel)
    b.ops.object.empty_add(type="PLAIN_AXES")
    rotor = b.context.object
    rotor.name = f"{rate} beats per bar"
    for n in range(-6, 7):
        trace = []
        for j in range(320):
            phase = tau * j / 320
            amplitude = 0.259 * cos(phase * rate / 2)
            trace.append(polar(r + n * amplitude / 6, phase, z + 0.108 + 0.032 * sin(phase * rate + n * 0.29)))
        wire(
            "Twisted ribbon",
            trace,
            0.009 if abs(n) < 6 else 0.013,
            glow if abs(n) == 6 else anodised if n % 2 else chrome,
            rotor,
        )
    for j in range(rate):
        theta = (j + 0.5) * tau / rate
        for size, h, material in [(0.118, 0.12, chrome), (0.088, 0.16, anodised), (0.057, 0.18, glow)]:
            disc("Pin", size, z + h, 0.08, material, 0.012, r * sin(theta), r * cos(theta), rotor)
    # spectrum.h beatPhase, applied to the angular position of each ribbon crossing.
    for f in range(1, s.frame_end + 1):
        bar = (f - 1) / 60
        rotor.rotation_euler.z = tau * (0.5 / rate - bar) - 0.95 * 0.28 * sin(tau * bar)
        rotor.keyframe_insert("rotation_euler", frame=f)

disc("Bridge", 1.092, 0.455, 0.22, steel, 0.045)
disc("Balance", 1.033, 0.493, 0.1, black, 0.038)
ring(0.96, 0.49, 0.012, gold)
graduations(0.92, 0.5, 64, 8, chrome)
for j in (-1, 1):
    disc("Collet", 0.142, 0.563, 0.084, gold, 0.023, 0.25 * j, 0)
    disc("Fixed harmonic", 0.097, 0.604, 0.062, opal, 0.028, 0.25 * j, 0)
write("HBA", 0, 0.44, 0.501, 0.172, ink)
write("3 X 1 2", 0, -0.44, 0.501, 0.132, ink)
disc("Downbeat", 0.071, 0.08, 0.09, ruby, 0.02, 0, 4.13)
light((-5, 2, 5), (0.53, 0.79, 1), 470, 9, 0.8)
light((1, 6, 3), (0.99, 0.88, 0.76), 660, 8, 0.56)
light((7, -1, 2), (0.23, 0.72, 1), 590, 5, 1)
light((-6, -4, 2), (1, 0.27, 0.045), 400, 3, 0.44)
light((1, -3, 8), (1, 0.92, 0.84), 320, 5, 2.8)
b.ops.object.camera_add()
cam = b.context.object
s.camera = cam
cam.data.lens = 53
cam.data.dof.use_dof = True
cam.data.dof.aperture_fstop = 0.65
for f, pos, point in [
    (1, (-2, -5, 1.8), (-0.65, -2.44, 0.32)),
    (36, (1, -6, 3.2), (0.28, -1.9, 0.27)),
    (37, (5, -2, 2.5), (2.18, 0.12, 0.24)),
    (72, (4, -4, 4), (0.43, 0.27, 0.4)),
    (73, (-3, -10, 11), (-1.75, -0.21, 0.2)),
    (180, (0, -9, 16), (-2.24, -0.1, 0.2)),
    (181, (4, -3, 1.8), (1.4, -0.9, 0.28)),
    (240, (0, -8, 10), (0, 0, 0.17)),
    (241, (0, -10, 12), (0, 0, 0.23)),
    (300, (-3, -7, 5), (-1, -1, 0.18)),
    (301, (-3, -9, 11), (-2.23, -0.25, 0.25)),
    (420, (0.1, -9, 17), (-2.84, -0.25, 0.2)),
]:
    cam.location = pos
    orient(cam, point)
    cam.data.dof.focus_distance = (Vector(pos) - Vector(point)).length
    cam.data.dof.keyframe_insert("focus_distance", frame=f)
    for prop in ["location", "rotation_euler"]:
        cam.keyframe_insert(prop, frame=f)
s.frame_set(134)
b.ops.wm.save_as_mainfile(filepath=str(out / "Night Ferry.blend"), relative_remap=False)
