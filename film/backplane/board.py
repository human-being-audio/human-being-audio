"""Blender 5.2. A sound running along a circuit board, pulled into three lanes and put back together.

Every stream is as thick as the sound in it: the walkthrough's drum loop, split and driven by Backplane's own engine
(`streams.py`). It runs from left to right at four units a second. Blue is lane A, white is lane B, teal is lane C, and a
stream that has been through an effect turns amber. The board, the blocks and the way they plug in are drawings.

Run: Blender -b -P backplane/board.py -- <shot> <out dir> [first last [step]]
"""

import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

DATA = Path.home() / ".cache/hba-media/work/backplane/streams.json"
SPEED, ROWS = 4.0, 200
BLUE, WHITE, TEAL, AMBER = (0.03, 0.36, 1.0), (0.82, 0.86, 1.0), (0.02, 0.62, 0.42), (1.0, 0.24, 0.02)
LANES = (("A", 1.45, BLUE), ("B", 0.0, WHITE), ("C", -1.45, TEAL))
IN, OUT_X = -4.4, 4.4  # where the splitter and the block that joins the lanes stand
HEIGHT = 0.62

args = sys.argv[sys.argv.index("--") + 1 :]
SHOT, OUT = args[0], Path(args[1])

# shot: (frames, lap second it starts at, blocks as (lane, x, frame it lands), camera from, to, look from, to, lens)
SHOTS = {
    "title": (255, 0.0, (), (-6.6, -6.4, 2.7), (-2.4, -7.6, 2.5), (-3.0, 0, 0.7), (0.3, 0, 1.15), 38),
    "whole": (285, 2.8, (("", 0.0, 96),), (-4.6, -5.6, 1.9), (-1.2, -6.6, 2.3), (-1.4, 0, 0.75), (0.9, 0, 0.7), 40),
    "split": (
        300,
        5.6,
        (("C", 0.2, 120), ("A", -0.6, 146)),
        (-7.4, -4.6, 2.5),
        (3.4, -6.6, 3.0),
        (-3.6, 0.2, 0.6),
        (2.9, 0, 0.55),
        36,
    ),
    "back": (240, 8.4, (), (1.4, -5.4, 2.2), (5.6, -5.4, 1.9), (2.4, 0, 0.6), (5.0, 0, 0.6), 38),
    "macro1": (100, 0.0, (), (-1.6, -4.6, 1.5), (-0.7, -4.4, 1.4), (0.2, -1.0, 0.65), (0.7, -0.9, 0.65), 52),
    "macro2": (
        100,
        4.2,
        (("A", 0.9, -90), ("C", 0.9, -90)),
        (-2.0, -2.9, 2.6),
        (-1.0, -2.9, 2.4),
        (0.4, 0, 0.6),
        (0.9, 0, 0.6),
        44,
    ),
    "macro3": (
        100,
        7.0,
        (("C", 1.4, -90), ("B", 1.4, -90)),
        (-1.4, 4.9, 1.5),
        (-0.4, 4.7, 1.4),
        (0.7, 1.0, 0.6),
        (1.1, 1.0, 0.6),
        50,
    ),
    "macro4": (100, 1.4, (("B", 0.6, 42),), (2.6, -3.6, 1.7), (2.0, -3.7, 1.6), (0.7, 0, 0.75), (0.6, 0, 0.7), 46),
    "macro5": (100, 9.8, (("B", 0.0, -90),), (-0.6, -3.0, 4.9), (0.5, -3.0, 5.0), (0.2, 0, 0.4), (0.8, 0, 0.4), 38),
    "end": (
        360,
        0.0,
        (("C", 0.2, -90), ("A", -0.6, -90)),
        (2.2, -6.0, 2.0),
        (-1.0, -9.6, 3.6),
        (0.6, 0, 0.6),
        (0, 0, 0.9),
        38,
    ),
}
frames, lap, blocks, cam0, cam1, look0, look1, lens = SHOTS[SHOT]
WHOLE = SHOT == "whole"

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.frame_start, scene.frame_end = 1, frames
scene.render.fps = 30
scene.render.resolution_x, scene.render.resolution_y = 1920, 1080
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.compression = 15
scene.view_settings.view_transform = "Standard"
scene.render.engine = "BLENDER_EEVEE"
scene.eevee.taa_render_samples = 16
scene.eevee.use_raytracing = True
scene.eevee.ray_tracing_options.resolution_scale = "2"
scene.eevee.use_shadows = True
scene.world = bpy.data.worlds.new("Room")
scene.world.use_nodes = True
scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.0005, 0.0006, 0.0008, 1)


def material(name, color, metallic, roughness, glow=0.0, coat=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"].inputs
    p["Base Color"].default_value = (*color, 1)
    p["Metallic"].default_value = metallic
    p["Roughness"].default_value = roughness
    p["Coat Weight"].default_value = coat
    if glow:
        p["Emission Color"].default_value = (*color, 1)
        p["Emission Strength"].default_value = glow
    return m


def flowing(name):
    """A stream's own colour and heat, point by point."""
    m = material(name, (0.02, 0.02, 0.02), 0, 0.22, coat=0.4)
    nodes, links = m.node_tree.nodes, m.node_tree.links
    p = nodes["Principled BSDF"].inputs
    tint, heat = nodes.new("ShaderNodeAttribute"), nodes.new("ShaderNodeAttribute")
    tint.attribute_name, heat.attribute_name = "tint", "heat"
    links.new(tint.outputs["Color"], p["Emission Color"])
    links.new(tint.outputs["Color"], p["Base Color"])
    # hottest where the surface faces us, so a round thing keeps its roundness
    facing, dim, times = (
        nodes.new("ShaderNodeLayerWeight"),
        nodes.new("ShaderNodeMapRange"),
        nodes.new("ShaderNodeMath"),
    )
    facing.inputs["Blend"].default_value = 0.42
    dim.inputs["To Min"].default_value, dim.inputs["To Max"].default_value = 1.0, 0.16
    times.operation = "MULTIPLY"
    links.new(facing.outputs["Facing"], dim.inputs["Value"])
    links.new(heat.outputs["Fac"], times.inputs[0])
    links.new(dim.outputs["Result"], times.inputs[1])
    links.new(times.outputs[0], p["Emission Strength"])
    return m


board = material("Board", (0.006, 0.009, 0.012), 0.25, 0.27, coat=0.35)
brass = material("Brass", (0.52, 0.29, 0.09), 1.0, 0.3)
trace = material("Trace", (0.07, 0.05, 0.025), 1.0, 0.38)
case = material("Case", (0.03, 0.034, 0.044), 0.8, 0.36, coat=0.5)
glass = material("Window", AMBER, 0, 0.3, 1.5)


def cube(name, size, where, mat, bevel=0.0):
    bpy.ops.mesh.primitive_cube_add(size=1, location=where)
    o = bpy.context.object
    o.name, o.scale = name, size
    bpy.ops.object.transform_apply(location=False, scale=True)
    o.data.materials.append(mat)
    if bevel:
        mod = o.modifiers.new("Round", "BEVEL")
        mod.width, mod.segments = bevel, 4
        for poly in o.data.polygons:
            poly.use_smooth = True
    return o


def strips(name, boxes, mat):
    """Many small boxes in one mesh: (x, y, z, width, depth, height), z the underside."""
    corners = np.array([(x, y, z) for x in (-0.5, 0.5) for y in (-0.5, 0.5) for z in (0, 1)])
    faces = np.array([(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (1, 5, 7, 3), (0, 2, 6, 4)])
    points = np.concatenate([corners * b[3:] + b[:3] for b in np.array(boxes, float)])
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(points.tolist(), [], np.concatenate([faces + 8 * n for n in range(len(boxes))]).tolist())
    mesh.materials.append(mat)
    o = bpy.data.objects.new(name, mesh)
    scene.collection.objects.link(o)
    return o


def furniture():
    cube("Board", (60, 40, 0.2), (0, 0, -0.1), board)
    rng = np.random.default_rng(4)
    lines, pins = [], []
    for y in np.arange(-9, 9.01, 0.145):
        near = min(abs(y - lane) for _, lane, _ in LANES) if not WHOLE else abs(y)
        if near < 0.42:
            continue
        x = -16.0
        while x < 16:
            length = rng.uniform(1.2, 6)
            if rng.random() < 0.62:
                lines.append((x + length / 2, y, 0, length, 0.024, 0.004))
                pins += [(x, y, 0, 0.055, 0.055, 0.012), (x + length, y, 0, 0.055, 0.055, 0.012)]
            x += length + rng.uniform(0.2, 1.4)
    strips("Traces", lines, trace)
    strips("Pads", pins, brass)
    combs = []
    for y in (0.0,) if WHOLE else [lane for _, lane, _ in LANES]:
        for x in np.arange(-13, 13.1, 1.6):
            combs += [(x, y - 0.5, 0, 0.05, 0.05, 0.2), (x, y + 0.5, 0, 0.05, 0.05, 0.2)]
        combs += [(-0.0, y - 0.62, 0, 26, 0.016, 0.006), (0.0, y + 0.62, 0, 26, 0.016, 0.006)]
    strips("Guides", combs, brass)
    if not WHOLE:
        for x in (IN, OUT_X):
            cube("Gate", (0.85, 4.5, 1.34), (x, 0, 0.67), case, 0.09)
            strips(
                "Gate pins",
                [(x + s * 0.36, y, 0, 0.05, 0.05, 0.05) for s in (-1, 1) for y in np.arange(-2.1, 2.11, 0.15)],
                brass,
            )
            for name, y, color in LANES:
                seam = material(f"Seam {name}{x}", color, 0, 0.4, 2.2)
                cube("Seam", (0.5, 0.03, 0.012), (x, y, 1.343), seam)


def louvres(x, y, wide):
    """Slits over the top and down both sides, so the effect is seen working inside."""
    slits = [(x + k * 0.13, y, 1.247, 0.03, wide * 0.6, 0.008) for k in range(-2, 3)]
    return slits + [(x + k * 0.13, y + s * (wide / 2), 0.4, 0.03, 0.01, 0.52) for k in range(-2, 3) for s in (-1, 1)]


def plugs():
    """An effect as a block that drops over its lane, with a lit window once it is in."""
    made = []
    for lane, x, lands in blocks:
        y = next((at for name, at, _ in LANES if name == lane), 0.0)
        wide = 1.35 if WHOLE else 1.02
        parts = [
            cube("Effect", (1.05, wide, 1.18), (x, y, 0.66), case, 0.075),
            strips("Window", louvres(x, y, wide), glass),
            strips(
                "Teeth",
                [
                    (x + s, y + side * wide * 0.36, 0.0, 0.05, 0.05, 0.12)
                    for s in np.arange(-0.44, 0.45, 0.11)
                    for side in (-1, 1)
                ],
                brass,
            ),
        ]
        made.append((lane, x, lands, parts, [p.location.z for p in parts]))
    return made


def softbox(where, size, energy, color, at=(0, 0, 0.5)):
    light = bpy.data.lights.new("Softbox", "AREA")
    light.shape, light.size, light.size_y, light.energy, light.color = "RECTANGLE", *size, energy, color
    o = bpy.data.objects.new("Softbox", light)
    scene.collection.objects.link(o)
    o.location = where
    o.rotation_euler = (Vector(at) - o.location).to_track_quat("-Z", "Y").to_euler()


furniture()
plugged = plugs()
softbox((0, 6.5, 5.0), (14, 1.4), 260, (0.7, 0.85, 1.0))
softbox((-9.0, -2.0, 3.6), (1.2, 5), 120, (0.65, 0.82, 1.0))
softbox((9.0, -1.0, 3.2), (1.0, 5), 100, (1.0, 0.86, 0.7))
softbox((0.0, -10.0, 6.0), (10, 2.0), 95, (0.85, 0.92, 1.0))

ALONG, AROUND = 900, 72
levels = json.loads(DATA.read_text())
turn = np.linspace(0, 2 * math.pi, AROUND, endpoint=False)
ring = np.stack([np.cos(turn), np.sin(turn)], 1)
grain = np.random.default_rng(1).random((ROWS * 4, AROUND))
for axis in (0, 1):  # a step or two wide, so it reads as a rough skin and not as static
    grain = (grain + np.roll(grain, 1, axis) + np.roll(grain, 2, axis)) / 3
grain = (grain - grain.mean()) / grain.std() * 0.27 + 0.5


class Stream:
    def __init__(self, name, y, color, first, last, dry, driven):
        self.name, self.y, self.color, self.dry, self.driven = name, y, np.array(color), dry, driven
        self.x = np.linspace(first, last, ALONG)
        faces = [
            (i * AROUND + j, i * AROUND + (j + 1) % AROUND, (i + 1) * AROUND + (j + 1) % AROUND, (i + 1) * AROUND + j)
            for i in range(ALONG - 1)
            for j in range(AROUND)
        ]
        self.mesh = bpy.data.meshes.new(f"Stream {name}")
        self.mesh.from_pydata(np.zeros((ALONG * AROUND, 3)).tolist(), [], faces)
        self.mesh.polygons.foreach_set("use_smooth", np.ones(len(faces), bool))
        self.mesh.attributes.new("heat", "FLOAT", "POINT")
        self.mesh.attributes.new("tint", "FLOAT_COLOR", "POINT")
        self.mesh.materials.append(flowing(f"Flow {name}"))
        scene.collection.objects.link(bpy.data.objects.new(f"Stream {name}", self.mesh))
        self.lamps = []
        for x in np.arange(math.ceil(first) + 0.5, last, 2.2):
            light = bpy.data.lights.new("Lamp", "POINT")
            light.color, light.shadow_soft_size, light.use_shadow = self.color.tolist(), 0.3, False
            o = bpy.data.objects.new("Lamp", light)
            o.location = (x, y, 0.95)
            scene.collection.objects.link(o)
            self.lamps.append((x, light))

    def pose(self, second, cut):
        """`cut` is where an effect starts, and how far its sound has run down the lane since it landed."""
        row = np.floor((second - self.x / SPEED) * ROWS).astype(int)
        dry, driven = self.dry[row % len(self.dry)], self.driven[row % len(self.dry)]
        wet = np.zeros(ALONG)
        for x, reach in cut:
            wet = np.maximum(wet, (self.x > x) * np.clip((x + reach - self.x) * 3, 0, 1))
        level = dry * (1 - wet) + driven * wet
        level = np.convolve(np.pad(level, 2, "edge"), (0.12, 0.23, 0.3, 0.23, 0.12), "valid")
        radius = 0.045 + 0.46 * level**0.8
        rough = 0.5 * grain[row % len(grain)] if self.name == "C" else 0.09 * grain[row % len(grain)]
        rough = rough - rough.mean(1, keepdims=True)
        rough = rough + wet[:, None] * 0.32 * (grain[(row + 77) % len(grain)] - 0.5)
        reach = radius[:, None] * (1 + rough)
        points = np.stack(
            [np.repeat(self.x[:, None], AROUND, 1), self.y + reach * ring[:, 0], HEIGHT + reach * ring[:, 1]], 2
        )
        self.mesh.vertices.foreach_set("co", points.astype("f4").ravel())
        heat = (0.24 + 1.5 * level) if self.color[0] > 0.5 else (0.45 + 2.7 * level)
        heat = heat * (1 - wet) + (0.6 + 1.8 * level) * wet
        self.mesh.attributes["heat"].data.foreach_set("value", np.repeat(heat, AROUND).astype("f4"))
        tint = self.color * (1 - wet[:, None]) + np.array(AMBER) * wet[:, None]
        tint = np.concatenate([tint, np.ones((ALONG, 1))], 1)
        self.mesh.attributes["tint"].data.foreach_set("color", np.repeat(tint, AROUND, 0).astype("f4").ravel())
        self.mesh.update()
        for x, light in self.lamps:
            i = int(np.argmin(abs(self.x - x)))
            light.energy = 26 * float(level[max(0, i - 12) : i + 12].mean())
            light.color = tint[i, :3].tolist()


dry, driven = levels["dry"], levels["driven"]
streams = []
if WHOLE:
    streams.append(Stream("", 0, (0.62, 0.74, 1.0), -11, 11, np.array(dry["whole"]), np.array(driven["whole"])))
else:
    for n, (name, y, color) in enumerate(LANES):
        streams.append(Stream(name, y, color, IN, OUT_X, np.array(dry["lanes"][n]), np.array(driven["lanes"][n])))
    streams.append(Stream("in", 0, (0.62, 0.74, 1.0), -14, IN, np.array(dry["whole"]), np.array(dry["whole"])))
    streams.append(Stream("out", 0, (0.62, 0.74, 1.0), OUT_X, 14, np.array(dry["whole"]), np.array(driven["whole"])))

camera = bpy.data.objects.new("Camera", bpy.data.cameras.new("Camera"))
scene.collection.objects.link(camera)
scene.camera = camera
camera.data.lens = lens
camera.data.dof.use_dof = True
camera.data.dof.aperture_fstop = 1.8 if SHOT.startswith("macro") else 4.0


def pose(f):
    second = lap + 11.2 + f / 30
    for stream in streams:
        cut = [(x, SPEED * max(0, f - lands - 6) / 30) for lane, x, lands, *_ in plugged if lane == stream.name]
        stream.pose(second, cut)
    for _, _, lands, parts, rest in plugged:
        fall = min(1, max(0, (f - lands + 16) / 16)) if lands > 0 else 1
        lift = (
            3.4 * (1 - fall) ** 2 if fall < 1 else 0.05 * math.exp(-(f - lands) / 3) * abs(math.sin((f - lands) * 1.1))
        )
        for part, z in zip(parts, rest, strict=True):
            part.location.z = z + lift
            part.hide_render = lands > 0 and f < lands - 16
    t = (f - 1) / max(1, frames - 1)
    t = 0.5 * t + 0.5 * t * t * (3 - 2 * t)
    where, at = Vector(cam0).lerp(Vector(cam1), t), Vector(look0).lerp(Vector(look1), t)
    camera.location = where
    camera.rotation_euler = (at - where).to_track_quat("-Z", "Y").to_euler()
    camera.data.dof.focus_distance = (at - where).length


OUT.mkdir(parents=True, exist_ok=True)
a, b, step = (int(v) for v in (args[2:5] + ["1", str(frames), "1"][len(args[2:5]) :]))
for f in range(a, b + 1, step):
    path = OUT / f"{f:04}.png"
    if path.exists():
        continue
    pose(f)
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)
