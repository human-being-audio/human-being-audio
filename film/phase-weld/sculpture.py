"""Blender 5.2. Twenty-four slabs, one per band Phase Weld listens in, moved by the plug-in's own readings.

Green is the track. Amber is the key. In `carve`, `part` and `attract` the height and the gap of every slab are the gain
and the parting the engine reported (`telemetry.py`). `duck` turns every slab down together, as a compressor does, and
`lock` draws two sine waves as their phases meet: those two are drawings, not measurements.

Run: Blender -b -P phase-weld/sculpture.py -- <shot> <out dir> [first last [step]]
"""

import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
DATA = HERE.parent / "build/phase-weld"
BANDS, PITCH, DEPTH = 24, 0.25, 1.5
GREEN, AMBER = (0.07, 0.62, 0.13), (1.0, 0.33, 0.045)

args = sys.argv[sys.argv.index("--") + 1 :]
SHOT, OUT = args[0], Path(args[1])

# shot: (telemetry, frames, first row, camera from, camera to, look from, look to, lens)
SHOTS = {
    "title": ("part", 282, 0, (0, -10.4, 2.5), (0, -7.3, 1.9), (0, 0, 0.95), (0, 0, 0.8), 40),
    "duck": ("part", 384, 0, (-4.4, -7.4, 3.1), (-2.6, -8.0, 2.6), (0, 0, 0.45), (0.2, 0, 0.5), 42),
    "key": ("carve", 309, 0, (4.8, -7.0, 3.4), (3.0, -7.9, 2.7), (0, 0, 0.6), (0, 0, 0.6), 42),
    "carve": ("carve", 156, 60, (-3.4, -5.6, 2.9), (-2.2, -6.2, 2.5), (-0.2, 0, 0.45), (0, 0, 0.5), 42),
    "part": ("part", 156, 30, (0.0, -6.6, 5.4), (0.0, -5.4, 6.4), (0, 0, 0.2), (0, 0, 0.2), 38),
    "attract": ("attract", 156, 20, (3.6, -5.8, 2.5), (2.2, -6.5, 2.2), (0, 0, 0.8), (0, 0, 0.85), 42),
    "lock": (None, 285, 0, (-1.4, -7.2, 1.7), (1.0, -7.0, 1.4), (0, 0, 0.85), (0, 0, 0.85), 40),
    "macro1": (None, 84, 60, (2.6, -3.4, 1.15), (1.5, -3.3, 1.0), (0.6, 0, 0.85), (0, 0, 0.85), 50),
    "macro2": ("part", 84, 96, (-4.6, -1.0, 1.5), (-4.3, 0.5, 1.6), (0, 0, 0.55), (0, 0, 0.55), 45),
    "macro3": ("carve", 84, 24, (-3.4, -2.6, 1.15), (-2.7, -2.9, 1.05), (0.2, 0, 0.6), (0.4, 0, 0.6), 50),
    "macro4": ("part", 84, 170, (4.4, -3.0, 2.0), (3.7, -3.6, 1.8), (0, 0, 0.5), (0, 0, 0.5), 45),
    "macro5": ("attract", 84, 90, (-2.0, -4.2, 1.3), (-0.9, -4.2, 1.2), (0, 0, 1.0), (0.2, 0, 1.0), 50),
    "end": ("part", 390, 20, (0, -7.2, 1.9), (0, -11.6, 3.0), (0, 0, 0.8), (0, 0, 1.0), 40),
}
source, frames, first, cam0, cam1, look0, look1, lens = SHOTS[SHOT]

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


def lit(name, color):
    """A glow whose strength is the object's own colour alpha, so one material serves every keyframed rod."""
    m = material(name, color, 0, 0.4, 1)
    nodes, links = m.node_tree.nodes, m.node_tree.links
    info = nodes.new("ShaderNodeObjectInfo")
    links.new(info.outputs["Alpha"], nodes["Principled BSDF"].inputs["Emission Strength"])
    return m


body = material("Anodised", (0.035, 0.17, 0.065), 0.9, 0.34, coat=0.5)
edge, ember = lit("Edge", GREEN), lit("Ember", AMBER)
pale = lit("Sum", (0.95, 0.93, 0.8))
floor = material("Floor", (0.007, 0.008, 0.01), 0.2, 0.3)


def link(mesh, name, mat):
    o = bpy.data.objects.new(name, mesh)
    scene.collection.objects.link(o)
    mesh.materials.append(mat) if not mesh.materials else None
    return o


def box(name, size, mat, bevel):
    bpy.ops.mesh.primitive_cube_add(size=1)
    o = bpy.context.object
    o.name = name
    o.scale = size
    bpy.ops.object.transform_apply(scale=True)
    # stand on its base so a height scale grows upward
    for v in o.data.vertices:
        v.co.z += size[2] / 2
    mod = o.modifiers.new("Round", "BEVEL")
    mod.width, mod.segments = bevel, 3
    o.data.materials.append(mat)
    for poly in o.data.polygons:
        poly.use_smooth = True
    return o


bpy.ops.mesh.primitive_plane_add(size=80)
bpy.context.object.data.materials.append(floor)


def softbox(where, size, energy, color, at=(0, 0, 0.5)):
    light = bpy.data.lights.new("Softbox", "AREA")
    light.shape, light.size, light.size_y, light.energy, light.color = "RECTANGLE", *size, energy, color
    o = bpy.data.objects.new("Softbox", light)
    scene.collection.objects.link(o)
    o.location = where
    o.rotation_euler = (Vector(at) - o.location).to_track_quat("-Z", "Y").to_euler()


softbox((0, 3.5, 5.5), (9, 1.6), 150, (0.75, 0.9, 1.0))
softbox((-6.5, -2.5, 3.2), (1.2, 4), 80, (0.7, 1.0, 0.82))
softbox((6.5, -1.5, 2.6), (1.0, 4), 55, (1.0, 0.8, 0.62))
softbox((-3.0, -9.0, 5.0), (7, 2.2), 230, (0.82, 1.0, 0.9))
softbox((5.0, -8.0, 0.8), (0.5, 3), 40, (0.7, 0.95, 1.0))


def smooth(row, k, n=1):
    """Three-frame mean: the plug-in's rows are 30 a second and hits land between them."""
    a = [row[max(0, min(len(row) - 1, k + j))] for j in range(-n, n + 1)]
    return [sum(v) / len(a) for v in zip(*a, strict=True)]


def slabs():
    data = json.loads((DATA / f"{source}.json").read_text())
    peak = max(max(r) for r in data["main"])
    bands = []
    for b in range(BANDS):
        x = (b - (BANDS - 1) / 2) * PITCH
        mean = sum(r[b] for r in data["main"]) / len(data["main"]) / peak
        halves = []
        for side in (-1, 1):
            o = box(f"Band {b + 1} {'near' if side < 0 else 'far'}", (PITCH * 0.7, DEPTH, 1), body, 0.028)
            halves.append((side, o, box("Edge", (PITCH * 0.13, DEPTH * 0.93, 0.014), edge, 0.004)))
        bands.append((x, 0.42 + 0.62 * mean, halves, box(f"Key {b + 1}", (PITCH * 0.2, PITCH * 0.2, 1), ember, 0.02)))

    def pose(f):
        last = len(data["gain"]) - 1
        k = (first + f - 1) % (2 * last)
        k = min(k, 2 * last - k)  # there and back, never a jump
        gains, parts, keyed = (smooth(data[n], k) for n in ("gain", "part", "key"))
        loud = sum(keyed) / BANDS
        for (x, rest, halves, rod), gain, part, keys in zip(bands, gains, parts, keyed, strict=True):
            gap = 0.0
            if SHOT == "duck":
                height = rest * (1 - 0.72 * min(1, loud / 0.3))
            elif source == "part":
                height, gap = rest, 0.86 * part
            elif source == "attract":
                height = rest * 0.8 + 0.085 * gain
            else:
                height = max(0.07, rest * 1.25 + gain * 0.062)
            if SHOT == "key":  # the track alone, then the key arrives, then the track answers
                keys *= min(1, max(0, (f - 60) / 90))
                height = rest * 1.25 + (height - rest * 1.25) * min(1, max(0, (f - 150) / 60))
            for side, o, strip in halves:
                y = side * (DEPTH / 2 + 0.012 + gap)
                o.location, o.scale = (x, y, 0), (1, 1, height)
                strip.location = (x, y, height - 0.003)
                strip.color[3] = 0.55 + 0.7 * (gap + max(0, gain) / 10)
            # the key stands in the gap it opens; elsewhere it hangs over the track, as long as it is loud
            if source == "part":
                rod.location, rod.scale = (x, 0, 0), (1, 1, 0.03 + 1.5 * keys + (0.25 if SHOT == "duck" else 0))
            else:
                rod.location, rod.scale = (x, 0, height + 0.1), (1, 1, max(0.02, 0.9 * keys))
            rod.color[3] = 0.62 + 0.6 * keys

    return pose


def ribbon(name, mat, y, thickness, n=180):
    curve = bpy.data.curves.new(name, "CURVE")
    curve.dimensions, curve.bevel_depth, curve.bevel_resolution = "3D", thickness, 6
    line = curve.splines.new("POLY")
    line.points.add(n - 1)
    curve.materials.append(mat)
    o = bpy.data.objects.new(name, curve)
    scene.collection.objects.link(o)
    return o, line, y, n


def waves():
    """The kick's wave and the bass's. The bass turns until both push the same way; the sum grows behind them."""
    kick, bass, total = (
        ribbon("Kick", ember, -0.34, 0.03),
        ribbon("Bass", edge, 0.06, 0.03),
        ribbon("Sum", pale, 0.95, 0.045),
    )
    start, end = (70, 150) if SHOT == "lock" else (-2, -1)

    def pose(f):
        turn = min(1, max(0, (f - start) / (end - start)))
        turn = turn * turn * (3 - 2 * turn)
        offset, run = math.radians(168) * (1 - turn), f / 30 * 2.2
        for (_, line, y, n), kind in ((kick, 0), (bass, 1), (total, 2)):
            co = []
            for i in range(n):
                x = (i / (n - 1) - 0.5) * 9.5
                a, b = math.sin(x * 1.9 - run), math.sin(x * 1.9 - run + offset)
                co += (x, y, 0.95 + 0.42 * (a, b, a + b)[kind], 1)
            line.points.foreach_set("co", co)
        for (o, *_), glow in ((kick, 0.95), (bass, 0.9), (total, 0.08 + 0.85 * turn)):
            o.color[3] = glow
            o.data.update_tag()

    return pose


pose = slabs() if source else waves()

camera = bpy.data.objects.new("Camera", bpy.data.cameras.new("Camera"))
scene.collection.objects.link(camera)
scene.camera = camera
camera.data.lens = lens
camera.data.dof.use_dof = True
camera.data.dof.aperture_fstop = 2.2 if SHOT.startswith("macro") else 5.0


def aim(f):
    t = (f - 1) / max(1, frames - 1)
    t = 0.5 * t + 0.5 * t * t * (3 - 2 * t)
    where, at = Vector(cam0).lerp(Vector(cam1), t), Vector(look0).lerp(Vector(look1), t)
    camera.location = where
    camera.rotation_euler = (at - where).to_track_quat("-Z", "Y").to_euler()
    camera.data.dof.focus_distance = (at - where).length


OUT.mkdir(parents=True, exist_ok=True)
a, b, step = (int(v) for v in (args[2:5] + ["1", str(frames), "1"][len(args[2:5]) :]))
if len(args) == 2:
    a, b, step = 1, frames, 1
for f in range(a, b + 1, step):
    path = OUT / f"{f:04}.png"
    if path.exists():
        continue
    pose(f)
    aim(f)
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)
