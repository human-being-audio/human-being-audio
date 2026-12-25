"""Blender 5.2. A drum break as the barrel of a music box, and the eight rings it is really made of.

One turn is the break's four bars. A ring stands out by how loud its layer is at that moment, on a 45 dB scale, measured
from what Live played (`weigh.py`); before it comes apart, every ring carries the whole break. A hit lights as it passes
the bar of light. The barrel, and the way rings lift out or change places, are drawings.

Run: Blender -b -P breakbone/spine.py -- <shot> <out dir> [first last [step]]
"""

import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Vector

DATA = Path.home() / ".cache/hba-media/work/breakbone/rings.json"
HUES = (45, 78, 56, 212, 162, 122, 328, 268)  # the plug-in's own lane colours, kick to room
KICK, SNARE, GHOST, TOMS = 0, 1, 2, 5
BONE = (0.72, 0.6, 0.47)
TURN = 168  # frames in four bars
HEAD = math.radians(166)  # where the bar of light stands: in front, on the line from the axle to the camera
WIDE, INNER, BASE, REACH = 0.5, 0.62, 1.0, 0.92
STEP16 = 2 * math.pi / 64

args = sys.argv[sys.argv.index("--") + 1 :]
SHOT, OUT = args[0], Path(args[1])

# shot: frames, first frame's place in the break, camera from, to, look from, to, lens
SHOTS = {
    "title": (270, 0, (-3.4, -10.0, 2.4), (0.4, -9.8, 2.1), (-0.4, 0, 1.15), (0.1, 0, 1.15), 44),
    "whole": (240, 60, (-2.2, -8.6, 1.9), (0.6, -9.4, 2.1), (-0.3, 0, 0.1), (0, 0, 0.1), 44),
    "split": (440, 24, (-0.6, -9.6, 2.1), (0, -11.4, 2.4), (0, 0, 0.0), (0, 0, -0.25), 44),
    "back": (280, 100, (0, -11.4, 2.4), (0.8, -8.8, 1.9), (0, 0, -0.25), (0, 0, 0.05), 44),
    "macro1": (105, 20, (-3.2, -6.4, 1.9), (-2.9, -6.0, 1.7), (-2.7, 0, 0.6), (-2.6, 0, 0.65), 38),
    "macro2": (105, 8, (-2.4, -5.6, 1.6), (-2.0, -5.3, 1.4), (-2.1, 0, 0.0), (-2.05, 0, 0.0), 38),
    "macro3": (105, 0, (-4.4, -6.4, 1.8), (-4.1, -6.1, 1.6), (-3.4, 0, 0.1), (-3.35, 0, 0.1), 38),
    "macro4": (105, 20, (-0.6, -7.8, 2.0), (0.0, -7.5, 1.8), (0.2, 0, 0.2), (0.5, 0, 0.2), 38),
    "macro5": (105, 128, (-1.4, -6.6, 1.8), (-1.1, -6.3, 1.6), (-1.5, 0, 0.1), (-1.4, 0, 0.1), 38),
    "macro6": (105, 0, (-2.8, -7.8, 2.0), (-2.2, -7.5, 1.8), (-1.6, 0, 0.1), (-1.5, 0, 0.1), 38),
    "end": (360, 0, (1.4, -10.6, 2.3), (0, -13.6, 2.9), (0.2, 0, 1.05), (0, 0, 1.4), 44),
    "cover": (1, 66, (-7.6, -8.8, 2.6), (-7.6, -8.8, 2.6), (-3.7, 0, 0.05), (-3.7, 0, 0.05), 44),
}
frames, begin, cam0, cam1, look0, look1, lens = SHOTS[SHOT]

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
scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.0006, 0.0006, 0.0007, 1)


def soft(t, a, b):
    """0 before a, 1 after b, easing between."""
    u = min(1.0, max(0.0, (t - a) / (b - a)))
    return u * u * (3 - 2 * u)


def lane_color(hue, light=0.74, chroma=0.16):
    """The plug-in's oklch colour as linear RGB."""
    a, b = chroma * math.cos(math.radians(hue)), chroma * math.sin(math.radians(hue))
    long = (light + 0.3963377774 * a + 0.2158037573 * b) ** 3
    mid = (light - 0.1055613458 * a - 0.0638541728 * b) ** 3
    short = (light - 0.0894841775 * a - 1.2914855480 * b) ** 3
    rgb = (
        4.0767416621 * long - 3.3077115913 * mid + 0.2309699292 * short,
        -1.2684380046 * long + 2.6097574011 * mid - 0.3413193965 * short,
        -0.0041960863 * long - 0.7034186147 * mid + 1.7076147010 * short,
    )
    return tuple(min(1.0, max(0.0, v)) for v in rgb)


def surface(name, color):
    """Bone until `split` turns it the lane's colour. Wherever a hit has just passed the bar of light, it glows."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nodes, links = m.node_tree.nodes, m.node_tree.links
    p = nodes["Principled BSDF"].inputs
    p["Roughness"].default_value, p["Coat Weight"].default_value = 0.34, 0.35

    def node(kind, operation=None, *values):
        n = nodes.new(kind)
        if operation:
            n.operation = operation
        for k, v in enumerate(values):
            if v is not None:
                n.inputs[k].default_value = v
        return n

    split = node("ShaderNodeValue")
    split.name = "split"
    tint, lit = node("ShaderNodeMix"), node("ShaderNodeMix")
    for mix, first, last in ((tint, BONE, tuple(0.5 * v for v in color)), (lit, (1.0, 0.5, 0.2), color)):
        mix.data_type = "RGBA"
        mix.inputs["A"].default_value, mix.inputs["B"].default_value = (*first, 1), (*last, 1)
        links.new(split.outputs[0], mix.inputs["Factor"])
    links.new(tint.outputs["Result"], p["Base Color"])
    links.new(lit.outputs["Result"], p["Emission Color"])
    # how far round, in turns, this point is past the bar of light
    place, home, here, axes = (
        node("ShaderNodeNewGeometry"),
        node("ShaderNodeObjectInfo"),
        node("ShaderNodeVectorMath", "SUBTRACT"),
        node("ShaderNodeSeparateXYZ"),
    )
    links.new(place.outputs["Position"], here.inputs[0])
    links.new(home.outputs["Location"], here.inputs[1])
    links.new(here.outputs[0], axes.inputs[0])
    angle, past = node("ShaderNodeMath", "ARCTAN2"), node("ShaderNodeMath", "SUBTRACT", None, HEAD)
    turns, wrapped = (
        node("ShaderNodeMath", "DIVIDE", None, 2 * math.pi),
        node("ShaderNodeMath", "FLOORED_MODULO", None, 1),
    )
    fade, glow = node("ShaderNodeMath", "MULTIPLY", None, -13.0), node("ShaderNodeMath", "EXPONENT")
    links.new(axes.outputs["Z"], angle.inputs[0])
    links.new(axes.outputs["Y"], angle.inputs[1])
    for a, b in ((angle, past), (past, turns), (turns, wrapped), (wrapped, fade), (fade, glow)):
        links.new(a.outputs[0], b.inputs[0])
    # a ring glows by its own layer, or by the whole break while it is still part of it
    level, all_of_it, share = node("ShaderNodeAttribute"), node("ShaderNodeAttribute"), node("ShaderNodeMix")
    level.attribute_name, all_of_it.attribute_name = "level", "all"
    whole = node("ShaderNodeValue")
    whole.name = "whole"
    links.new(whole.outputs[0], share.inputs["Factor"])
    links.new(level.outputs["Fac"], share.inputs["A"])
    links.new(all_of_it.outputs["Fac"], share.inputs["B"])
    heat, rest = node("ShaderNodeMath", "POWER", None, 2.2), node("ShaderNodeMath", "MULTIPLY", None, 0.1)
    power = node("ShaderNodeValue")
    power.name = "power"
    flash, total, out = (
        node("ShaderNodeMath", "MULTIPLY_ADD"),
        node("ShaderNodeMath", "MULTIPLY"),
        node("ShaderNodeMath", "MULTIPLY"),
    )
    links.new(share.outputs["Result"], heat.inputs[0])
    flare = node("ShaderNodeMath", "MULTIPLY_ADD", None, 4.6, 0.9)
    links.new(split.outputs[0], flare.inputs[0])
    links.new(split.outputs[0], rest.inputs[0])
    links.new(glow.outputs[0], flash.inputs[0])
    links.new(flare.outputs[0], flash.inputs[1])
    links.new(rest.outputs[0], flash.inputs[2])
    links.new(flash.outputs[0], total.inputs[0])
    links.new(heat.outputs[0], total.inputs[1])
    links.new(total.outputs[0], out.inputs[0])
    links.new(power.outputs[0], out.inputs[1])
    links.new(out.outputs[0], p["Emission Strength"])
    return m


def plain(name, color, metallic, roughness, glow=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"].inputs
    p["Base Color"].default_value = (*color, 1)
    p["Metallic"].default_value, p["Roughness"].default_value = metallic, roughness
    if glow:
        p["Emission Color"].default_value, p["Emission Strength"].default_value = (*color, 1), glow
    return m


rings = json.loads(DATA.read_text())
WHOLE = np.array(rings["whole"])
LEVELS = [np.array(row) for row in rings["lanes"]]
AROUND = len(WHOLE)
# a point of the break is under the bar of light when it plays
turn = HEAD - 2 * math.pi * np.arange(AROUND) / AROUND
CORNERS = 6


def shape(level, bevel=0.03):
    """A ring's points: six corners across, all the way round. Without a bevel, rings side by side make one barrel."""
    level = np.convolve(np.concatenate([level[-2:], level, level[:2]]), (0.1, 0.2, 0.4, 0.2, 0.1), "valid")
    outer = BASE + REACH * level**1.5
    across = [
        (-WIDE / 2, np.full(AROUND, INNER)),
        (-WIDE / 2, outer - bevel),
        (-WIDE / 2 + bevel, outer),
        (WIDE / 2 - bevel, outer),
        (WIDE / 2, outer - bevel),
        (WIDE / 2, np.full(AROUND, INNER)),
    ]
    rows = [np.stack([np.full(AROUND, x), r * np.cos(turn), r * np.sin(turn)], 1) for x, r in across]
    return np.stack(rows, 1).reshape(-1, 3)


class Ring:
    def __init__(self, n, level, changed=None):
        self.home = (n - 3.5) * WIDE
        points = shape(level)
        k, c = np.arange(AROUND)[:, None], np.arange(CORNERS)[None]
        a, b = k * CORNERS + c, k * CORNERS + (c + 1) % CORNERS
        d, e = ((k + 1) % AROUND) * CORNERS + c, ((k + 1) % AROUND) * CORNERS + (c + 1) % CORNERS
        faces = np.stack([a, b, e, d], 2).reshape(-1, 4)
        self.mesh = bpy.data.meshes.new(f"Ring {n}")
        self.mesh.from_pydata(points.tolist(), [], faces.tolist())
        self.mesh.polygons.foreach_set("use_smooth", np.ones(len(faces), bool))
        ends = np.empty(len(self.mesh.edges) * 2, int)
        self.mesh.edges.foreach_get("vertices", ends)
        same = ends[::2] % CORNERS == ends[1::2] % CORNERS
        self.mesh.attributes.new("sharp_edge", "BOOLEAN", "EDGE").data.foreach_set("value", same)
        for name, row in (("level", level), ("all", WHOLE)):
            self.mesh.attributes.new(name, "FLOAT", "POINT").data.foreach_set("value", np.repeat(row, CORNERS))
        self.material = surface(f"Lane {n}", lane_color(HUES[n]))
        self.mesh.materials.append(self.material)
        self.thing = bpy.data.objects.new(f"Ring {n}", self.mesh)
        scene.collection.objects.link(self.thing)
        self.thing.shape_key_add(name="Own")
        self.thing.shape_key_add(name="whole").data.foreach_set("co", shape(WHOLE, 0.0005).astype("f4").ravel())
        if changed is not None:
            self.thing.shape_key_add(name="changed").data.foreach_set("co", shape(changed).astype("f4").ravel())

    def pose(self, spin, split=1.0, gap=0.0, whole=0.0, changed=0.0, move=(0, 0, 0), size=(1, 1, 1), power=1.0):
        side = self.home / WIDE
        self.thing.location = (self.home + side * gap + move[0], move[1], move[2])
        self.thing.rotation_euler = (spin, 0, 0)
        self.thing.scale = size
        keys = self.thing.data.shape_keys.key_blocks
        keys["whole"].value = whole
        if "changed" in keys:
            keys["changed"].value = changed
        nodes = self.material.node_tree.nodes
        for name, value in dict(split=split, power=power, whole=whole).items():
            nodes[name].outputs[0].default_value = value


def softbox(where, size, energy, color, at=(0, 0, 0)):
    light = bpy.data.lights.new("Softbox", "AREA")
    light.shape, light.size, light.size_y, light.energy, light.color = "RECTANGLE", *size, energy, color
    o = bpy.data.objects.new("Softbox", light)
    scene.collection.objects.link(o)
    o.location = where
    o.rotation_euler = (Vector(at) - o.location).to_track_quat("-Z", "Y").to_euler()
    return light


def without_tom():
    """For the relabelling: the fill's twelfth step leaves the snare's ring and stands on the toms'."""
    first, last = round(60 / 64 * AROUND) - 3, round(62.4 / 64 * AROUND)
    snare, toms = LEVELS[SNARE].copy(), LEVELS[TOMS].copy()
    wrong = snare.copy()
    wrong[first:last] = np.maximum(wrong[first:last], np.linspace(0.86, 0.5, last - first))
    toms[first:last] = np.maximum(toms[first:last], np.linspace(1.0, 0.7, last - first))
    low = LEVELS[TOMS].copy()
    low[first:last] = np.minimum(low[first:last], 0.45)
    return wrong, snare, low, toms


levels, after = list(LEVELS), {}
if SHOT == "macro5":
    levels[SNARE], after[SNARE], levels[TOMS], after[TOMS] = without_tom()
column = [Ring(n, level, after.get(n)) for n, level in enumerate(levels)]
new_kick = Ring(KICK, LEVELS[KICK]) if SHOT == "macro3" else None

floor = bpy.data.meshes.new("Floor")
floor.from_pydata([(-40, -40, -2.05), (40, -40, -2.05), (40, 40, -2.05), (-40, 40, -2.05)], [], [(0, 1, 2, 3)])
floor.materials.append(plain("Floor", (0.006, 0.006, 0.007), 0.0, 0.22))
scene.collection.objects.link(bpy.data.objects.new("Floor", floor))
axle = bpy.ops.mesh.primitive_cylinder_add(radius=0.16, depth=30, rotation=(0, math.pi / 2, 0), vertices=64)
bpy.context.object.data.materials.append(plain("Axle", (0.32, 0.2, 0.12), 1.0, 0.28))
bpy.ops.object.shade_smooth()
reach = BASE + REACH + 0.1
bpy.ops.mesh.primitive_cylinder_add(radius=0.009, depth=40, rotation=(0, math.pi / 2, 0), vertices=24)
bar = bpy.context.object
bar.location = (0, reach * math.cos(HEAD), reach * math.sin(HEAD))
bar.data.materials.append(plain("Bar of light", (1.0, 0.45, 0.16), 0, 0.4, 2.4))

top = softbox((0, 2.4, 6.0), (13, 1.2), 420, (1.0, 0.93, 0.85))
softbox((-8.5, -2.5, 3.4), (1.2, 5), 210, (1.0, 0.82, 0.66))
softbox((8.5, -1.5, 3.2), (1.2, 5), 170, (0.66, 0.8, 1.0))
front = softbox((0, -9.5, 5.4), (11, 1.6), 260, (1.0, 0.95, 0.9))

camera = bpy.data.objects.new("Camera", bpy.data.cameras.new("Camera"))
scene.collection.objects.link(camera)
scene.camera = camera
camera.data.lens = lens
camera.data.dof.use_dof = True
camera.data.dof.aperture_fstop = 2.8 if SHOT.startswith("macro") else 5.6

APART = 0.5


def pose(f):
    spin = 2 * math.pi * (begin + f - 1) / TURN
    if SHOT in ("title", "whole"):
        bright = 1 + 1.9 * soft(f, 66, 78) * (1 - soft(f, 96, 116)) if SHOT == "whole" else 1
        top.energy, front.energy = 420 * bright, 260 * bright
        for ring in column:
            ring.pose(spin, split=0, whole=1, power=bright)
    elif SHOT == "split":
        for n, ring in enumerate(column):
            seep = soft(f, 34 + 7 * n, 74 + 7 * n)
            apart = soft(f, 112, 190)
            ring.pose(spin, split=seep, gap=APART * apart, whole=1 - soft(f, 70, 150))
    elif SHOT == "back":
        for ring in column:
            ring.pose(spin, split=1 - soft(f, 62, 104), gap=APART * (1 - soft(f, 10, 58)), whole=soft(f, 24, 74))
    elif SHOT == "cover":
        for ring in column:
            ring.pose(spin, gap=0.2)
    elif SHOT == "end":
        for ring in column:
            closed = soft(f, 20, 90)
            ring.pose(spin, split=1, gap=APART * (1 - closed))
    else:
        u = soft(f, 26, 74)
        for n, ring in enumerate(column):
            quiet = dict(power=0.18)
            if SHOT == "macro1":
                mine = dict(move=(0, -0.45 * u, 0.8 * u), power=1.0) if n == SNARE else quiet
                ring.pose(spin + (4 * STEP16 * u if n == SNARE else 0), gap=0.1, **mine)
            elif SHOT == "macro2":
                size = 0.8 + 0.42 * u
                ring.pose(spin, gap=0.14, **(dict(size=(1, size, size), power=0.4 + 0.6 * u) if n == GHOST else quiet))
            elif SHOT == "macro3":
                gone = dict(move=(-0.3 * u, 3.6 * u, 0.5 * u), power=1 - u) if n == KICK else quiet
                ring.pose(spin, gap=0.14, **gone)
            elif SHOT == "macro4":
                mine = dict(move=(4.2 * u, -1.9 * math.sin(math.pi * u) - 0.7 * u, 0.0), power=1.0)
                ring.pose(spin, gap=0.05, **(mine if n == SNARE else quiet))
            elif SHOT == "macro5":
                mine = n in (SNARE, TOMS)
                ring.pose(spin, gap=0.12, changed=u if mine else 0.0, power=0.9 if mine else 0.18)
            else:
                beat = (f - 1) // 10
                jump = (
                    np.random.default_rng([n, beat]).integers(-6, 7),
                    np.random.default_rng([n, beat + 1]).integers(-6, 7),
                )
                step = jump[0] + (jump[1] - jump[0]) * soft((f - 1) % 10, 0, 4)
                ring.pose(spin + 2 * STEP16 * step, gap=0.12)
        if new_kick:
            come = 1 - u
            new_kick.pose(
                spin, gap=0.14, move=(-0.25 * come, -3.2 * come, 0.3 * come), size=(1.25, 1.14, 1.14), power=0.75
            )
    t = (f - 1) / max(1, frames - 1)
    if SHOT == "split":
        t = soft(f, 60, 200)
    elif SHOT == "back":
        t = 0.75 * soft(f, 10, 110) + 0.25 * t
    else:
        t = 0.5 * t + 0.5 * t * t * (3 - 2 * t)
    where, at = Vector(cam0).lerp(Vector(cam1), t), Vector(look0).lerp(Vector(look1), t)
    camera.location = where
    camera.rotation_euler = (at - where).to_track_quat("-Z", "Y").to_euler()
    camera.data.dof.focus_distance = (Vector((at.x, -1.2, at.z)) - where).length


OUT.mkdir(parents=True, exist_ok=True)
a, b, step = (int(v) for v in (args[2:5] + ["1", str(frames), "1"][len(args[2:5]) :]))
if SHOT == "split" and a == 1:  # where each ring stands once they are apart, for the words under them
    pose(frames)
    bpy.context.view_layer.update()
    spots = [world_to_camera_view(scene, camera, Vector((ring.thing.location.x, -1.4, -0.6))) for ring in column]
    (OUT.parent / "spots.json").write_text(json.dumps([[round(s.x, 4), round(1 - s.y, 4)] for s in spots]))
for f in range(a, b + 1, step):
    path = OUT / f"{f:04}.png"
    if path.exists():
        continue
    pose(f)
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)
