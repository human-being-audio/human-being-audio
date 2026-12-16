"""Build the kinetic sculpture and studio. Run inside Blender."""

import sys
from math import cos, sin, tau
from pathlib import Path

import bmesh
import bpy
from mathutils import Quaternion, Vector

sys.path.insert(0, str(Path(__file__).parent))
from shots import FRAMES, RIBS, camera, rib  # noqa: E402  # Blender -P omits script directory

OUT = Path(__file__).resolve().parents[1] / "public" / "metal"
OUT.mkdir(exist_ok=True, parents=True)
BUILD = Path(__file__).resolve().parent / "build"
BUILD.mkdir(exist_ok=True)
scene = bpy.context.scene


def setup():
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete()
    p = bpy.context.preferences.addons["cycles"].preferences
    p.compute_device_type = "METAL"
    p.get_devices()
    for device in p.devices:
        device.use = device.type == "METAL"
    assert any(d.use for d in p.devices), "Use a Metal-capable Mac"
    r = scene.render
    r.engine = "CYCLES"
    r.resolution_x, r.resolution_y, r.resolution_percentage = 2560, 1440, 100

    r.fps = 30
    r.image_settings.file_format = "PNG"
    r.image_settings.compression = 10
    r.image_settings.color_mode = "RGB"
    r.use_persistent_data = True
    c = scene.cycles
    c.device = "GPU"
    c.samples = 18
    c.use_adaptive_sampling = False
    c.max_bounces = 3
    c.diffuse_bounces = 0
    c.glossy_bounces = 3
    c.denoiser = "OPENIMAGEDENOISE"
    c.use_denoising = True
    c.denoising_use_gpu = True
    c.denoising_quality = "FAST"
    scene.view_settings.look = "AgX - Medium High Contrast"
    scene.world.node_tree.nodes["Background"].inputs[0].default_value = (
        0.003,
        0.004,
        0.007,
        1,
    )
    scene.world.cycles.sampling_method = "NONE"
    r.compositor_device = "GPU"
    group = bpy.data.node_groups.new("Halation", "CompositorNodeTree")
    scene.compositing_node_group = group
    group.interface.new_socket(
        name="Image", in_out="OUTPUT", socket_type="NodeSocketColor"
    )
    view = group.nodes.new("CompositorNodeRLayers")
    view.location.x = -250
    bloom = group.nodes.new("CompositorNodeGlare")
    bloom.inputs["Type"].default_value = "Bloom"
    bloom.inputs["Threshold"].default_value = 0.85
    bloom.inputs["Size"].default_value = 0.44
    bloom.inputs["Strength"].default_value = 0.19
    bloom.inputs["Saturation"].default_value = 1.3
    output = group.nodes.new("NodeGroupOutput")
    output.location.x = 240
    group.links.new(view.outputs["Image"], bloom.inputs[0])
    group.links.new(bloom.outputs["Image"], output.inputs[0])
    scene.frame_start = 1
    scene.frame_end = 168
    bpy.ops.object.camera_add()
    scene.camera = bpy.context.object
    scene.camera.rotation_mode = "QUATERNION"
    scene.camera.data.lens = 60
    scene.camera.data.dof.use_dof = True


def material(name, rgb, roughness=0, emission=0):
    m = bpy.data.materials.new(name)
    tree = m.node_tree
    shader = tree.nodes.get("Principled BSDF")
    if emission:
        shader = tree.nodes.new("ShaderNodeEmission")
        shader.inputs[0].default_value = (*rgb, 1)
        shader.inputs[1].default_value = emission
        tree.links.new(shader.outputs[0], tree.nodes["Material Output"].inputs[0])
        if name == "Arc":
            rgb_node = tree.nodes.new("ShaderNodeObjectInfo")
            rgb_node.location.x = -340
            tree.links.new(rgb_node.outputs["Color"], shader.inputs[0])
        m.cycles.emission_sampling = "NONE"
    else:
        shader.inputs["Base Color"].default_value = (*rgb, 1)
        shader.inputs["Metallic"].default_value = 1
        shader.inputs["Roughness"].default_value = roughness
    return m


def softbox(pos, size, colour, power):
    bpy.ops.mesh.primitive_plane_add(location=pos)
    lamp = bpy.context.object
    lamp.name = "Softbox"
    lamp.visible_camera = False
    lamp.rotation_euler = (-Vector(pos)).to_track_quat("Z", "Y").to_euler()
    lamp.scale = (*size, 1)
    lamp.data.materials.append(material("Light", colour, emission=power))


def sculpture():
    metals = [
        material("Titanium", (0.66, 0.7, 0.79), 0.143),
        material("Gunmetal", (0.065, 0.084, 0.125), 0.19),
        material("Bright cut", (0.83, 0.90, 0.96), 0.09),
        material("Arc", (1, 0.054, 0.005), emission=5),
    ]
    # A turned profile, material indices label each outgoing edge.
    profile = [
        (-0.033, 0.718, 2),
        (-0.044, 0.730, 0),
        (-0.044, 0.768, 1),
        (-0.044, 0.774, 2),
        (-0.044, 0.78, 0),
        (-0.044, 0.88, 0),
        (-0.044, 0.93, 0),
        (-0.044, 0.946, 1),
        (-0.044, 0.952, 0),
        (-0.044, 0.965, 2),
        (-0.042, 0.978, 2),
        (-0.034, 0.992, 2),
        (-0.026, 1, 0),
        (-0.012, 1, 1),
        (-0.008, 0.996, 3),
        (0.008, 0.996, 1),
        (0.012, 1, 0),
        (0.026, 1, 2),
        (0.034, 0.992, 2),
        (0.044, 0.978, 0),
        (0.044, 0.77, 2),
        (0.044, 0.73, 2),
        (0.033, 0.718, 1),
        (0.017, 0.718, 3),
        (-0.017, 0.718, 1),
    ]
    n = 384
    vertices = [
        (x, r * cos(tau * i / n), r * sin(tau * i / n))
        for x, r, _ in profile
        for i in range(n)
    ]
    faces = []
    for j in range(len(profile)):
        a, b = n * j, n * ((j + 1) % len(profile))
        for i in range(n):
            k = (i + 1) % n
            faces.append((a + i, b + i, b + k, a + k))
    mesh = bpy.data.meshes.new("Machined profile")
    mesh.from_pydata(vertices, [], faces)
    for mat in metals:
        mesh.materials.append(mat)
    for i, face in enumerate(mesh.polygons):
        face.material_index = profile[i // n][2]
        if i // n == 5 and i % 6 == 0:
            face.material_index = 3 if i % 48 == 0 else 1
        if i // n == 4 and i % 48 == 0:
            face.material_index = 1
        face.use_smooth = True
    mesh.update()
    profile_check = bmesh.new()
    profile_check.from_mesh(mesh)
    assert all(e.is_manifold for e in profile_check.edges), "Close the turned profile"
    assert profile_check.calc_volume(signed=True) < 0, (
        "Keep the inward winding of the two-sided production material"
    )
    profile_check.free()
    bpy.context.view_layer.update()
    objs = []
    for i in range(RIBS):
        o = bpy.data.objects.new(f"Resonator {i:02}", mesh)
        scene.collection.objects.link(o)
        objs.append(o)
    return objs


def pose(clip, i, objs):
    for j, o in enumerate(objs):
        x, y, z, rad, energy = rib(clip, i, j)
        level = 0.025 + 0.975 * energy
        o.color = (level, 0.033 * level, 0.0002 * level, 1)
        o.rotation_euler[0] = i * 0.017 + j * 0.013
        o.location = (x, y, z)
        o.scale = (1, rad, rad)
        for prop in ("location", "scale", "rotation_euler", "color"):
            o.keyframe_insert(data_path=prop, frame=i + 1)
    cam = scene.camera
    pos, target, roll, focus, aperture = camera(clip, i)
    cam.location = pos
    rotation = (Vector(target) - Vector(pos)).to_track_quat("-Z", "Y") @ Quaternion(
        (0, 0, 1), roll
    )
    if rotation.dot(cam.rotation_quaternion) < 0:
        rotation.negate()
    cam.rotation_quaternion = rotation
    cam.data.dof.focus_distance = focus
    cam.data.dof.aperture_fstop = aperture
    for prop in ("location", "rotation_quaternion"):
        cam.keyframe_insert(data_path=prop, frame=i + 1)
    for prop in ("focus_distance", "aperture_fstop"):
        cam.data.dof.keyframe_insert(data_path=prop, frame=i + 1)


def bake(clip):
    scene.render.filepath = f"//frames/{clip}-####"
    scene.frame_end = FRAMES[clip]
    scene.render.use_motion_blur = clip != "hook"
    scene.render.motion_blur_shutter = 0.32 if clip == "tunnel" else 0.20
    scene.camera.data.lens = 21 if clip == "tunnel" else 60
    for item in [*rings, scene.camera, scene.camera.data]:
        item.animation_data_clear()
    for frame in range(FRAMES[clip]):
        pose(clip, frame, rings)
    scene.frame_set(1)


def render(clip, frame):
    scene.frame_set(frame + 1)
    scene.render.filepath = str(BUILD / f"{clip}-{frame:04}.png")
    bpy.ops.render.render(write_still=True)


setup()
softbox((0, -3, 6), (10, 0.7), (0.86, 0.925, 1), 3)
softbox((0, -5, -3), (10, 0.32), (0.68, 0.83, 1), 4)
softbox((0, 5, 2), (12, 0.89), (0.68, 0.82, 1), 3.1)
softbox((-8, 0, 2), (0.44, 2.4), (1, 0.99, 0.96), 1.7)
softbox((7, 0, -1.5), (0.72, 2.4), (0.68, 0.86, 1), 1.5)
softbox((-1, -5, 1), (10, 0.09), (0.57, 0.7, 1), 2)
softbox((1, -5, 2.65), (8, 0.38), (0.57, 0.7, 1), 0.52)
softbox((-4, 4, -4), (5, 0.22), (1, 0.75, 0.55), 1.5)
rings = sculpture()
for arg in sys.argv[sys.argv.index("--") + 1 :]:
    clip, *samples = arg.split(",")
    if clip == "thumb":
        bake("hook")
        scene.frame_set(71)
        scene.render.use_motion_blur = False
        scene.render.resolution_percentage = 150
        scene.cycles.samples = 96
        scene.cycles.denoising_quality = "HIGH"
        scene.render.image_settings.compression = 35
        scene.render.filepath = str(OUT / "thumb.png")
        bpy.ops.render.render(write_still=True)
        continue
    bake(clip)
    if samples and samples != ["scene"]:
        for i in map(int, samples):
            render(clip, i)
    else:
        bpy.ops.wm.save_as_mainfile(filepath=str(OUT / f"{clip}.blend"), compress=True)
        if not samples:
            for i in range(FRAMES[clip]):
                render(clip, i)
