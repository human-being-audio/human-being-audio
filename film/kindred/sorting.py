"""Blender 5.2: a heap with one bead for every sound in the folder, which sorts itself into Kindred's own map.

    blender -b --factory-startup -P film/kindred/sorting.py -- map.json out shot [first last step percent]

The end of `sort` is the plug-in's map: the same places, the same colours, seen from straight above.
"""

import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

FAMILY = {
    "Kick": 0, "Snare": 1, "Clap": 2, "Closed hat": 3, "Open hat": 3, "Tom": 4, "Other drum": 5, "Synth bass": 6,
    "Electric bass": 6, "Synth lead": 7, "Synth pad": 7, "Synth keys": 7, "Piano": 8, "Harp": 9, "Recorder": 10,
    "Guitar": 11, "Other pitched": 12,
}  # fmt: skip
SPAN = 0.02  # metres per map unit: the map is 19 by 13.2
BEAD = 0.082
FPS = 30
FOUR, EIGHTH = 7.0, 0.3125  # when the four are heard in `heap`, and the gap between them: edit.py holds the read to it
FACE = ((-2.0, -1.7), (-0.5, -2.2), (0.9, -1.5), (2.1, -2.0))
SHOTS = {"heap": 22 * FPS, "sort": 10 * FPS, "drift": 14 * FPS}


def oklch(hue, light=0.76, chroma=0.135):
    """The plug-in's colour for a family, in linear light."""
    a, b = chroma * math.cos(math.radians(hue)), chroma * math.sin(math.radians(hue))
    long, m, s = (
        (light + x * a + y * b) ** 3
        for x, y in ((0.3963377774, 0.2158037573), (-0.1055613458, -0.0638541728), (-0.0894841775, -1.2914855480))
    )
    rgb = (
        4.0767416621 * long - 3.3077115913 * m + 0.2309699292 * s,
        -1.2684380046 * long + 2.6097574011 * m - 0.3413193965 * s,
        -0.0041960863 * long - 0.7034186147 * m + 1.7076147010 * s,
    )
    return [min(1, max(0, c)) for c in rgb]


def pile(n, r, rng):
    """Beads dropped one at a time onto a mound: each comes to rest on the highest one under it."""
    out = np.zeros((n, 3))
    for i in range(n):
        best = None
        for _ in range(7):
            a, d = rng.uniform(0, math.tau), abs(rng.normal(0, 1.45))
            x, y = d * math.cos(a), d * math.sin(a) * 0.85
            gap = (out[:i, 0] - x) ** 2 + (out[:i, 1] - y) ** 2
            near = gap < (2 * r) ** 2
            z = max(r, float((out[:i, 2][near] + np.sqrt((2 * r) ** 2 - gap[near])).max())) if near.any() else r
            if best is None or z < best[2]:
                best = (x, y, z)
        out[i] = best
    return out


def material(name, colour, metal=0.0, rough=0.4):
    m = bpy.data.materials.new(name)
    p = m.node_tree.nodes["Principled BSDF"].inputs
    p["Base Color"].default_value, p["Metallic"].default_value, p["Roughness"].default_value = (
        (*colour, 1),
        metal,
        rough,
    )
    return m


def beads(n):
    """One mesh point a bead, instanced as a sphere that carries the point's colour and glow."""
    me = bpy.data.meshes.new("Sounds")
    me.vertices.add(n)
    me.attributes.new("tint", "FLOAT_COLOR", "POINT")
    me.attributes.new("glow", "FLOAT", "POINT")
    me.attributes.new("size", "FLOAT", "POINT")
    ob = bpy.data.objects.new("Sounds", me)
    bpy.context.scene.collection.objects.link(ob)
    m = material("Bead", (0.5, 0.5, 0.5), 0.0, 0.32)
    t = m.node_tree
    p = t.nodes["Principled BSDF"]
    p.inputs["Coat Weight"].default_value = 0.35
    for name, socket, out in (
        ("tint", "Base Color", "Color"),
        ("tint", "Emission Color", "Color"),
        ("glow", "Emission Strength", "Fac"),
    ):
        a = t.nodes.new("ShaderNodeAttribute")
        a.attribute_type, a.attribute_name = "INSTANCER", name
        t.links.new(a.outputs[out], p.inputs[socket])
    g = bpy.data.node_groups.new("Beads", "GeometryNodeTree")
    g.interface.new_socket("Geometry", in_out="INPUT", socket_type="NodeSocketGeometry")
    g.interface.new_socket("Geometry", in_out="OUTPUT", socket_type="NodeSocketGeometry")
    i, o = g.nodes.new("NodeGroupInput"), g.nodes.new("NodeGroupOutput")
    ball, smooth, paint = (
        g.nodes.new("GeometryNodeMeshIcoSphere"),
        g.nodes.new("GeometryNodeSetShadeSmooth"),
        g.nodes.new("GeometryNodeSetMaterial"),
    )
    ball.inputs["Radius"].default_value, ball.inputs["Subdivisions"].default_value = BEAD, 4
    paint.inputs["Material"].default_value = m
    inst, size = g.nodes.new("GeometryNodeInstanceOnPoints"), g.nodes.new("GeometryNodeInputNamedAttribute")
    size.data_type, size.inputs["Name"].default_value = "FLOAT", "size"
    L = g.links.new
    L(i.outputs[0], inst.inputs["Points"])
    L(ball.outputs["Mesh"], smooth.inputs[0])
    L(smooth.outputs[0], paint.inputs["Geometry"])
    L(paint.outputs[0], inst.inputs["Instance"])
    L(size.outputs["Attribute"], inst.inputs["Scale"])
    L(inst.outputs[0], o.inputs[0])
    ob.modifiers.new("Beads", "NODES").node_group = g
    return ob


def area(name, at, size, power, colour, to=(0, 0, 0)):
    d = bpy.data.lights.new(name, "AREA")
    d.energy, d.size, d.color = power, size, colour
    o = bpy.data.objects.new(name, d)
    o.location = at
    o.rotation_euler = (Vector(to) - Vector(at)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.collection.objects.link(o)
    return o


def ease(x):
    x = np.clip(x, 0, 1)
    return x * x * x * (x * (6 * x - 15) + 10)


class Film:
    def __init__(self, sounds):
        rng = np.random.default_rng(7)
        self.n = len(sounds)
        self.map = np.array([[s["x"] * SPAN, -s["y"] * SPAN, BEAD] for s in sounds])
        self.colour = np.array([oklch((18 + 360 * FAMILY[s["role"]] / 13) % 360) for s in sounds])
        heap = pile(self.n, BEAD, rng)
        self.heap = heap[rng.permutation(self.n)]
        # The four everyone reaches for: spread over the face of the heap, each the bead there the camera sees best.
        eye = np.array([-1.2, -10.8, 2.7])
        ray = self.heap - eye
        depth = np.linalg.norm(ray, axis=1)

        def clear(i):
            ahead = (depth < depth[i]) & (np.arange(self.n) != i)
            return np.linalg.norm(np.cross(ray[ahead], ray[i] / depth[i]), axis=1).min()

        self.four = [
            int(max(np.flatnonzero(np.linalg.norm(self.heap[:, :2] - at, axis=1) < 0.4), key=clear)) for at in FACE
        ]
        # The top of the heap leaves first, as it must.
        height = np.argsort(np.argsort(-self.heap[:, 2] + rng.normal(0, 0.12, self.n))) / self.n
        self.leave = 0.8 + 4.2 * height + rng.uniform(0, 0.25, self.n)
        self.flight = 1.5 + 0.09 * np.linalg.norm(self.map - self.heap, axis=1) + rng.uniform(0, 0.3, self.n)
        self.arc = 0.7 + 0.16 * np.linalg.norm(self.map - self.heap, axis=1) + rng.uniform(0, 0.8, self.n)
        self.grey = np.array([0.105, 0.108, 0.12]) * rng.uniform(0.7, 1.35, (self.n, 1))
        self.ob = beads(self.n)

    def set(self, at, tint, glow, size):
        me = self.ob.data
        me.vertices.foreach_set("co", at.astype(np.float32).ravel())
        rgba = np.concatenate([tint, np.ones((self.n, 1))], 1).astype(np.float32)
        me.attributes["tint"].data.foreach_set("color", rgba.ravel())
        me.attributes["glow"].data.foreach_set("value", glow.astype(np.float32))
        me.attributes["size"].data.foreach_set("value", size.astype(np.float32))
        me.update()

    def heaped(self, t):
        glow, tint = np.zeros(self.n), self.grey.copy()
        for k, i in enumerate(self.four):
            since = t - FOUR - EIGHTH * k
            on = float(ease(since / 0.06) * (1 - ease((t - 14) / 1.5)))
            tint[i] = self.grey[i] * (1 - on) + np.array([1.0, 0.56, 0.24]) * on
            glow[i] = on * (0.75 + 2.2 * math.exp(-5 * max(0, since)))
        self.set(self.heap, tint, glow, np.ones(self.n))

    def sorting(self, t):
        u = ease((t - self.leave) / self.flight)[:, None]
        at = self.heap * (1 - u) + self.map * u
        at[:, 2] += (4 * u * (1 - u))[:, 0] * self.arc
        lit = ease((t - self.leave + 0.35) / 0.8)[:, None]
        landed = np.clip((t - self.leave - self.flight) / 0.6, 0, 1)
        flash = np.where((landed > 0) & (landed < 1), np.exp(-5 * landed), 0.0)
        glow = lit[:, 0] * (0.32 + 0.9 * flash)
        self.set(at, self.grey * (1 - lit) + self.colour * lit, glow, 1 + 0.12 * flash)

    def settled(self, t):
        wave = np.exp(-(((np.hypot(self.map[:, 0], self.map[:, 1]) - (t * 1.9 - 1.5)) / 0.55) ** 2))
        self.set(self.map, self.colour, 0.32 + 0.9 * wave, 1 + 0.1 * wave)


def lights(shot, t):
    """From overhead the floor mirrors the lamps, so they dim as the camera rises and the beads' own light takes over."""
    up = float(ease((t - 1.0) / 6.0)) if shot == "sort" else 0.0
    if shot == "drift":
        lamps = (("Key", 900, 900), ("Rim", 110, 110), ("Top", 420, 420))
    else:
        lamps = (("Key", 1500, 144), ("Rim", 220, 55), ("Top", 420, 882))
    for name, low, high in lamps:
        bpy.data.lights[name].energy = low + (high - low) * up


def look(cam, at, to, lens):
    cam.location = at
    cam.rotation_euler = (Vector(to) - Vector(at)).to_track_quat("-Z", "Y").to_euler()
    cam.data.lens = lens


def camera(cam, shot, t):
    def lerp(a, b, u):
        return tuple(x + (y - x) * u for x, y in zip(a, b, strict=True))

    low, high = (1.9, -9.6, 3.1), (0, -0.02, 31.0)
    if shot == "heap":
        u = t / 22
        look(cam, lerp((-3.2, -11.6, 2.5), low, float(ease(u) * 0.35 + u * 0.65)), (0, 0, 0.75), 50)
    elif shot == "sort":
        u = float(ease((t - 0.4) / 7.6))
        look(cam, lerp(low, high, u), lerp((0, 0, 0.75), (0, 0, 0), u), 50 - 4 * u)
    else:
        u = t / 14
        look(cam, lerp((-5.4, -7.8, 3.6), (4.6, -8.6, 4.6), u), lerp((-1.6, 0.3, 0), (1.2, 0.5, 0), u), 42)
        cam.data.dof.use_dof = True
        cam.data.dof.focus_distance, cam.data.dof.aperture_fstop = 9.3, 0.35


def stage():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    s = bpy.context.scene
    s.render.engine = "BLENDER_EEVEE"
    s.eevee.taa_render_samples, s.eevee.use_raytracing, s.eevee.use_shadows = 32, True, True
    s.render.resolution_x, s.render.resolution_y, s.render.fps = 1920, 1080, FPS
    s.render.image_settings.file_format = "PNG"
    s.view_settings.view_transform, s.view_settings.look = "AgX", "AgX - Medium High Contrast"
    s.world = bpy.data.worlds.new("Night")
    s.world.node_tree.nodes["Background"].inputs[0].default_value = (0.0012, 0.0012, 0.0018, 1)
    floor = bpy.data.meshes.new("Floor")
    floor.from_pydata([(-900, -900, 0), (900, -900, 0), (900, 900, 0), (-900, 900, 0)], [], [(0, 1, 2, 3)])
    ground = material("Floor", (0.0062, 0.0062, 0.0078), 0.0, 0.42)
    ground.node_tree.nodes["Principled BSDF"].inputs["Specular IOR Level"].default_value = 0.22
    floor.materials.append(ground)
    s.collection.objects.link(bpy.data.objects.new("Floor", floor))
    area("Key", (-6, -5, 9), 5, 900, (1, 0.94, 0.86))
    area("Rim", (6.5, 8, 5), 4, 1100, (0.62, 0.56, 1))
    area("Top", (0, 0, 15), 12, 420, (0.9, 0.92, 1))
    cam = bpy.data.objects.new("Camera", bpy.data.cameras.new("Camera"))
    s.collection.objects.link(cam)
    s.camera = cam
    return s, cam


def main():
    a = sys.argv[sys.argv.index("--") + 1 :]
    raw = json.loads(Path(a[0]).read_text())
    out, shot = Path(a[1]), a[2]
    first, last, step, percent = (int(x) for x in (a[3:] + [0, SHOTS.get(shot, 1) - 1, 1, 100][len(a[3:]) :]))
    s, cam = stage()
    s.render.resolution_percentage = percent
    film = Film(raw["sounds"] if isinstance(raw, dict) else raw)
    if shot == "times":  # when each bead of `sort` lands, for the mix
        out.write_text(json.dumps([round(float(t), 3) for t in film.leave + film.flight]))
        return
    play = {"heap": film.heaped, "sort": film.sorting, "drift": film.settled}[shot]
    (out / shot).mkdir(parents=True, exist_ok=True)
    for f in range(first, last + 1, step):
        path = out / shot / f"{f:04d}.png"
        if path.exists() and percent == 100:
            continue
        play(f / FPS)
        camera(cam, shot, f / FPS)
        lights(shot, f / FPS)
        s.render.filepath = str(path)
        bpy.ops.render.render(write_still=True)


main()
