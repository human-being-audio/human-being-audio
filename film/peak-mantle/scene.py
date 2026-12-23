"""Draws one of land.py's landscapes in Blender, a PNG a frame, into land/<shot>/. Frames already there are kept.

W=<work folder> blender -b --factory-startup -P peak-mantle/scene.py -- <shot> [first] [last] [height]"""

import os
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

W = Path(os.environ["W"])
STEP_X, STEP_Y = 0.42, 0.30  # between rods
HALF_X, HALF_Y = 0.175, 0.115  # of a rod
CHAMFER = 0.028
# seconds, position, target, lens in mm, f-stop
CAMERA = {
    "open": [(0, (-4.2, -5.6, 1.7), (0.7, 5, 0.9), 30, 1.2), (7, (-1.6, -6.8, 2.9), (0.3, 5, 0.7), 30, 1.4)],
    "title": [(0, (5.6, -4.2, 3.6), (-0.7, 6, 0.4), 30, 1.6), (9, (2.2, -7.4, 6.4), (0, 5.4, 0.1), 32, 2)],
    "outro": [(0, (-4.4, -5.4, 1.5), (0.6, 5, 0.9), 30, 1.3), (10, (0, -9.5, 8.6), (0, 6, 0), 32, 2.4)],
    "why1": [
        (0, (-11.2, 2.0, 3.6), (0.2, 7.4, 0.3), 30, 1.6),
        (4.6, (-9.9, -3.0, 3.3), (0.1, 6.8, 0.5), 31, 1.6),
        (8.2, (-6.2, -6.9, 2.7), (0.1, 6.0, 0.7), 32, 1.4),
        (12.2, (-1.0, -8.0, 2.3), (0, 5.8, 0.8), 32, 1.5),
        (16.4, (4.6, -7.2, 2.6), (-0.4, 6.4, 1.5), 28, 2),
    ],
    "why2": [(0, (5.0, -5.8, 2.35), (-0.6, 6.8, 1.5), 28, 2), (8.3, (7.2, -4.0, 2.7), (-0.8, 6.8, 1.1), 29, 2)],
    "why3": [
        (0, (6.4, -6.8, 2.55), (-0.4, 6.2, 1.2), 29, 1.8),
        (5, (3.4, -8.2, 2.7), (-0.2, 6.2, 1.2), 30, 1.8),
        (9.4, (-0.4, -7.8, 2.4), (0, 6.0, 1.3), 30, 1.8),
        (15.7, (-3.4, -7.6, 2.6), (0, 6.2, 1.6), 29, 2.2),
    ],
    "chirp": [
        (0, (-6.4, -3.6, 3.0), (0.2, 3.2, 0.5), 35, 1.5),
        (6.6, (-5.4, -3.9, 2.8), (0.6, 3.0, 0.7), 35, 1.5),
        (10.4, (-8.4, 1.6, 5.2), (0.2, 4.8, 0.1), 34, 2.2),
        (16, (-7.0, 0.2, 6.0), (0.4, 4.9, 0), 34, 2.4),
    ],
}


def stage(height):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    devices = bpy.context.preferences.addons["cycles"].preferences
    devices.compute_device_type = "METAL"
    devices.get_devices()
    for device in devices.devices:
        device.use = device.type == "METAL"
    cycles = scene.cycles
    cycles.device = "GPU"
    cycles.samples = 12
    cycles.use_denoising = True
    cycles.denoiser = "OPENIMAGEDENOISE"
    cycles.denoising_use_gpu = True
    cycles.use_adaptive_sampling = True
    cycles.adaptive_threshold = 0.05
    cycles.max_bounces = 4
    cycles.transparent_max_bounces = 6
    cycles.sample_clamp_indirect = 4
    cycles.caustics_reflective = False
    cycles.caustics_refractive = False
    render = scene.render
    render.use_persistent_data = True
    render.resolution_x, render.resolution_y = height * 16 // 9, height
    render.image_settings.file_format = "PNG"
    render.image_settings.compression = 15
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Medium High Contrast"
    # the rods see a dim blue sky, the camera a nearly black one
    scene.world = bpy.data.worlds.new("Stage")
    scene.world.use_nodes = True
    tree = scene.world.node_tree
    path, mix = tree.nodes.new("ShaderNodeLightPath"), tree.nodes.new("ShaderNodeMix")
    mix.data_type = "RGBA"
    mix.inputs[6].default_value = (0.016, 0.019, 0.027, 1)
    mix.inputs[7].default_value = (0.0012, 0.0012, 0.0016, 1)
    tree.links.new(path.outputs["Is Camera Ray"], mix.inputs[0])
    tree.links.new(mix.outputs[2], tree.nodes["Background"].inputs[0])
    return scene


def material(name, colour, metallic, roughness, emission=0.0):
    made = bpy.data.materials.new(name)
    made.use_nodes = True
    inputs = made.node_tree.nodes["Principled BSDF"].inputs
    inputs["Base Color"].default_value = (*colour, 1)
    inputs["Metallic"].default_value = metallic
    inputs["Roughness"].default_value = roughness
    if emission:
        inputs["Emission Color"].default_value = (*colour, 1)
        inputs["Emission Strength"].default_value = emission
    return made


def rod_material():
    """Dark metal that glows in the colour of its `glow` attribute, strongest at the top."""
    made = material("Rod", (0.075, 0.085, 0.105), 0.82, 0.27)
    tree = made.node_tree
    surface = tree.nodes["Principled BSDF"].inputs
    glow = tree.nodes.new("ShaderNodeAttribute")
    glow.attribute_name = "glow"
    power, scale = tree.nodes.new("ShaderNodeMath"), tree.nodes.new("ShaderNodeMath")
    power.operation, power.inputs[1].default_value = "POWER", 2.4
    scale.operation, scale.inputs[1].default_value = "MULTIPLY", 1.05
    tree.links.new(glow.outputs["Color"], surface["Emission Color"])
    tree.links.new(glow.outputs["Alpha"], power.inputs[0])
    tree.links.new(power.outputs[0], scale.inputs[0])
    tree.links.new(scale.outputs[0], surface["Emission Strength"])
    return made


def glass_material():
    made = bpy.data.materials.new("Glass")
    made.use_nodes = True
    tree = made.node_tree
    tree.nodes.clear()
    out, mix = tree.nodes.new("ShaderNodeOutputMaterial"), tree.nodes.new("ShaderNodeMixShader")
    clear, shine = tree.nodes.new("ShaderNodeBsdfTransparent"), tree.nodes.new("ShaderNodeBsdfGlossy")
    clear.inputs[0].default_value = (0.93, 0.95, 0.97, 1)
    shine.inputs["Roughness"].default_value = 0.06
    edge, scale = tree.nodes.new("ShaderNodeFresnel"), tree.nodes.new("ShaderNodeMath")
    edge.inputs[0].default_value = 1.28
    scale.operation, scale.inputs[1].default_value = "MULTIPLY", 0.38
    tree.links.new(edge.outputs[0], scale.inputs[0])
    tree.links.new(scale.outputs[0], mix.inputs[0])
    tree.links.new(clear.outputs[0], mix.inputs[1])
    tree.links.new(shine.outputs[0], mix.inputs[2])
    tree.links.new(mix.outputs[0], out.inputs[0])
    return made


def slab(name, location, size, surface):
    bpy.ops.mesh.primitive_cube_add(size=1, location=location)
    made = bpy.context.object
    made.name = name
    made.dimensions = size
    made.data.materials.append(surface)
    return made


def field(scene, rows, columns):
    """Every rod in one mesh, twelve corners each: the foot, the shoulder and the chamfered top."""
    x, y = np.meshgrid((np.arange(columns) - (columns - 1) / 2) * STEP_X, np.arange(rows) * STEP_Y)
    x, y, count = x.ravel()[:, None], y.ravel()[:, None], rows * columns
    corner = np.array([[-1, -1], [1, -1], [1, 1], [-1, 1]])
    points = np.zeros((count, 12, 3))
    for ring, inset in ((0, 0), (4, 0), (8, CHAMFER)):
        points[:, ring : ring + 4, 0] = x + corner[:, 0] * (HALF_X - inset)
        points[:, ring : ring + 4, 1] = y + corner[:, 1] * (HALF_Y - inset)
    points[:, :4, 2] = -1.6
    sides = []
    for i in range(4):
        j = (i + 1) % 4
        sides += [(i, j, 4 + j, 4 + i), (4 + i, 4 + j, 8 + j, 8 + i)]
    sides.append((8, 9, 10, 11))
    faces = (np.array(sides)[None] + np.arange(count)[:, None, None] * 12).reshape(-1, 4)
    mesh = bpy.data.meshes.new("Field")
    mesh.vertices.add(count * 12)
    mesh.loops.add(len(faces) * 4)
    mesh.polygons.add(len(faces))
    mesh.loops.foreach_set("vertex_index", faces.ravel().astype("i4"))
    mesh.polygons.foreach_set("loop_start", (np.arange(len(faces)) * 4).astype("i4"))
    mesh.vertices.foreach_set("co", points.ravel())
    mesh.update(calc_edges=True)
    mesh.validate()
    mesh.attributes.new("glow", "FLOAT_COLOR", "POINT")
    mesh.materials.append(rod_material())
    made = bpy.data.objects.new("Field", mesh)
    scene.collection.objects.link(made)
    return made, points


def ceiling(scene, width, depth):
    """A sheet of clear glass that catches the light, edged in the plug-in's orange."""
    holder = bpy.data.objects.new("Ceiling", None)
    scene.collection.objects.link(holder)
    rim = material("Edge", (1, 0.24, 0.03), 0.2, 0.3, 1.7)
    hair = material("Hair", (1, 0.30, 0.06), 0.2, 0.3, 0.55)
    side, near, far = width / 2 + 0.55, -0.75, depth + 0.5
    middle, long = (near + far) / 2, far - near
    parts = [slab("Sheet", (0, middle, 0), (2 * side, long, 0.03), glass_material())]
    parts += [slab("Edge", (x, middle, 0), (0.03, long, 0.03), rim) for x in (-side, side)]
    parts += [slab("Edge", (0, y, 0), (2 * side, 0.03, 0.03), rim) for y in (near, far)]
    parts += [slab("Hair", (0, near + long * i / 8, 0.017), (2 * side, 0.010, 0.004), hair) for i in range(1, 8)]
    for part in parts:
        part.parent = holder
    return holder, parts


def aim(thing, target):
    thing.rotation_euler = (Vector(target) - thing.location).to_track_quat("-Z", "Y").to_euler()


def light(position, target, colour, energy, width, height):
    bpy.ops.object.light_add(type="AREA", location=position)
    made = bpy.context.object
    made.data.shape = "RECTANGLE"
    made.data.size, made.data.size_y = width, height
    made.data.energy, made.data.color = energy, colour
    made.visible_camera = False
    aim(made, target)


def view(keys, t):
    """Position, target, lens and f-stop at a time: a cubic through the keys that slows into the first and the last."""
    i = max(0, min(len(keys) - 2, sum(t >= k[0] for k in keys) - 1))
    span = keys[i + 1][0] - keys[i][0]
    u = min(1, max(0, (t - keys[i][0]) / span))

    def through(part):
        before, a, b, after = (np.array(keys[max(0, min(len(keys) - 1, j))][part], float) for j in range(i - 1, i + 3))
        leave = (b - before) / (keys[i + 1][0] - keys[i - 1][0]) * span if i > 0 else (b - a) * 0.6
        arrive = (after - a) / (keys[i + 2][0] - keys[i][0]) * span if i + 2 < len(keys) else (b - a) * 0.6
        return (
            (2 * u**3 - 3 * u * u + 1) * a
            + (u**3 - 2 * u * u + u) * leave
            + (3 * u * u - 2 * u**3) * b
            + (u**3 - u * u) * arrive
        )

    return through(1), through(2), float(through(3)), float(through(4))


def main(shot, first=0, last=None, height=2160):
    data = np.load(W / f"land/{shot}.npz")
    rods, glow, glass, bed = data["H"], data["G"], data["ceil"], data["bed"]
    frames, rows, columns = rods.shape
    scene = stage(height)
    depth = rows * STEP_Y
    body, points = field(scene, rows, columns)
    slab("Floor", (0, depth / 2, -1.75), (900, 900, 0.2), material("Floor", (0.0025, 0.003, 0.004), 0.0, 0.6))
    holder, parts = ceiling(scene, columns * STEP_X, depth)
    light((0, depth + 7, 6.5), (0, depth * 0.35, 0), (0.55, 0.72, 1), 2300, 18, 2.2)
    light((-11, 3, 5), (0, 6, 0), (0.72, 0.84, 1), 760, 2.2, 14)
    light((10, -1, 3.2), (0, 5, 0.4), (1, 0.42, 0.16), 520, 1.4, 9)
    light((0, 3, 11), (0, 6, 0), (0.86, 0.92, 1), 420, 7, 14)
    bpy.ops.object.camera_add()
    camera = scene.camera = bpy.context.object
    camera.data.dof.use_dof = True
    camera.data.sensor_width = 36
    colour = np.zeros((rows * columns, 12, 4), "f4")
    colour[:, 4:, 3] = 1  # how strongly each corner glows: not at the foot
    for f in range(first, min(frames, last or frames)):
        path = W / f"land/{shot}/{f:04d}.png"
        if path.exists():
            continue
        top = rods[f].ravel()[:, None]
        points[:, 4:8, 2], points[:, 8:, 2] = top - CHAMFER, top
        colour[:, :, :3] = glow[f].reshape(-1, 1, 3)
        body.data.vertices.foreach_set("co", points.ravel())
        body.data.attributes["glow"].data.foreach_set("color", colour.ravel())
        body.data.update()
        body.data.update_tag()
        body.location.z = bed[f]
        holder.location.z = max(0, glass[f])
        for part in parts:
            part.hide_render = bool(glass[f] < 0)
        position, target, lens, stop = view(CAMERA[shot], f / 30)
        camera.location = position
        aim(camera, target)
        camera.data.lens = lens
        camera.data.dof.aperture_fstop = stop * 0.55
        camera.data.dof.focus_distance = float(np.linalg.norm(target - position)) * 0.82
        bpy.context.view_layer.update()
        scene.render.filepath = str(path)
        bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    name, *numbers = sys.argv[sys.argv.index("--") + 1 :]
    main(name, *map(int, numbers))
