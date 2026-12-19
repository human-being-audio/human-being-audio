# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Compact Cycles set for physical tutorial diagrams. Units are metres."""

from math import cos, sin

import bpy
import numpy as np
from mathutils import Vector

scene = bpy.context.scene
WHITE = (0.95, 0.96, 1)
SILVER = (0.56, 0.67, 0.82)
TEAL = (0.025, 0.94, 0.72)
ICE = (0.02, 0.5, 1)
PINK = (0.83, 0.046, 0.37)
VIOLET = (0.47, 0.12, 1)
GOLD = (1, 0.35, 0.036)
COPPER = (1, 0.115, 0.02)


def material(name, rgb, roughness):
    m = bpy.data.materials.new(name)
    shader = m.node_tree.nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = (*rgb, 1)
    shader.inputs["Metallic"].default_value = 1
    shader.inputs["Roughness"].default_value = roughness
    return m


def emission():
    m = bpy.data.materials.new("Signal")
    tree = m.node_tree
    shader = tree.nodes.new("ShaderNodeEmission")
    shader.inputs[1].default_value = 3.5
    info = tree.nodes.new("ShaderNodeObjectInfo")
    tree.links.new(info.outputs["Color"], shader.inputs[0])
    tree.links.new(shader.outputs[0], tree.nodes["Material Output"].inputs[0])
    m.cycles.emission_sampling = "NONE"
    return m


def paint(obj, rgb, intensity):
    obj.color = (*(v * intensity for v in rgb), 1)


def studio():
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete()
    p = bpy.context.preferences.addons["cycles"].preferences
    p.compute_device_type = "METAL"
    p.kernel_optimization_level = "OFF"
    p.get_devices()
    for device in p.devices:
        device.use = device.type == "METAL"
    assert any(d.use for d in p.devices), "Use Blender 5.2 with Metal"
    r = scene.render
    r.engine = "CYCLES"
    r.resolution_x, r.resolution_y, r.resolution_percentage = 1920, 1080, 100
    r.fps = 30
    r.image_settings.file_format = "PNG"
    r.image_settings.compression = 10
    r.image_settings.color_mode = "RGB"
    r.use_persistent_data = True
    c = scene.cycles
    c.device = "GPU"
    c.samples = 6
    c.use_adaptive_sampling = False
    c.max_bounces = 2
    c.diffuse_bounces = 0
    c.glossy_bounces = 2
    c.denoiser = "OPENIMAGEDENOISE"
    c.use_denoising = True
    c.denoising_use_gpu = True
    c.denoising_quality = "FAST"
    scene.view_settings.look = "AgX - Medium High Contrast"
    scene.world.node_tree.nodes["Background"].inputs[0].default_value = (
        0.006,
        0.007,
        0.011,
        1,
    )
    scene.world.cycles.sampling_method = "NONE"
    r.compositor_device = "GPU"
    group = bpy.data.node_groups.new("Soft glow", "CompositorNodeTree")
    scene.compositing_node_group = group
    group.interface.new_socket(name="Image", in_out="OUTPUT", socket_type="NodeSocketColor")
    view = group.nodes.new("CompositorNodeRLayers")
    bloom = group.nodes.new("CompositorNodeGlare")
    bloom.inputs["Type"].default_value = "Bloom"
    bloom.inputs["Threshold"].default_value = 0.78
    bloom.inputs["Size"].default_value = 0.35
    bloom.inputs["Strength"].default_value = 0.15
    output = group.nodes.new("NodeGroupOutput")
    group.links.new(view.outputs["Image"], bloom.inputs[0])
    group.links.new(bloom.outputs["Image"], output.inputs[0])
    bpy.ops.object.camera_add()
    scene.camera = bpy.context.object
    scene.camera.data.lens = 83


def light(pos, size, colour, power):
    bpy.ops.mesh.primitive_plane_add(location=pos)
    lamp = bpy.context.object
    lamp.visible_camera = False
    lamp.rotation_euler = (-Vector(pos)).to_track_quat("Z", "Y").to_euler()
    lamp.scale = (*size, 1)
    lamp.data.materials.append(luminous)
    paint(lamp, colour, power / 3.5)


def camera(angle, height=0.20, width=14):
    r = width * scene.camera.data.lens / 36
    cam = scene.camera
    loc = Vector(
        (
            r * sin(angle) * cos(height),
            -r * cos(angle) * cos(height),
            r * sin(height),
        )
    )
    cam.location = loc
    cam.rotation_euler = (-loc).to_track_quat("-Z", "Y").to_euler()


def box(pos, size, mat, bevel=0.03):
    k = (*size, mat.name, bevel)
    if k not in meshes:
        bpy.ops.mesh.primitive_cube_add(size=1, location=pos)
        o = bpy.context.object
        o.scale = size
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        if bevel:
            mod = o.modifiers.new("Chamfer", "BEVEL")
            mod.width = bevel
            mod.segments = 4
            bpy.ops.object.modifier_apply(modifier=mod.name)
        o.data.materials.append(mat)
        meshes[k] = o.data
    else:
        o = bpy.data.objects.new(mat.name, meshes[k])
        scene.collection.objects.link(o)
        o.location = pos
    return o


def glow(pos, size, rgb, intensity=0.85, bevel=0.012):
    o = box(pos, size, luminous, bevel)
    paint(o, rgb, intensity)
    return o


def line(points, radius, mat, colour=None, intensity=0.86):
    curve = bpy.data.curves.new("Trace", "CURVE")
    curve.dimensions = "3D"
    curve.bevel_depth = radius
    curve.bevel_resolution = 3
    spline = curve.splines.new("POLY")
    spline.points.add(len(points) - 1)
    o = bpy.data.objects.new("Trace", curve)
    scene.collection.objects.link(o)
    o.data.materials.append(mat)
    if colour:
        paint(o, colour, intensity)
    trace(o, points)
    return o


def trace(obj, points):
    arr = np.ones((len(points), 4), np.float32)
    arr[:, :3] = points
    obj.data.splines[0].points.foreach_set("co", arr.ravel())


studio()
luminous = emission()
chrome = material("Silver", (0.62, 0.71, 0.83), 0.16)
steel = material("Brushed steel", (0.22, 0.28, 0.37), 0.23)
graphite = material("Graphite", (0.065, 0.087, 0.13), 0.265)
matte = material("Carbon", (0.024, 0.027, 0.042), 0.39)
meshes = {}
light((0, -2, 7), (11, 1.15), (0.93, 0.94, 1), 2.3)
light((0, 5, 2), (10, 0.58), (0.75, 0.86, 1), 2)
light((0, -5, -2.8), (11, 0.42), (0.53, 0.78, 1), 1.7)
light((0, -5, 1), (8, 0.13), (0.65, 0.77, 1), 1)
light((-8, 1, 1), (1.4, 3.8), (0.96, 0.92, 0.86), 2)
light((8, 1, -1), (1.5, 3.8), (0.63, 0.81, 1), 2.5)
