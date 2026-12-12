# SPDX-License-Identifier: AGPL-3.0-or-later
"""Four physical studies of Blind Corner."""

import json
from math import cos, exp, pi, sin, tau

import bpy
import numpy as np
from stage import (
    COPPER,
    GOLD,
    ICE,
    PINK,
    SILVER,
    TEAL,
    VIOLET,
    WHITE,
    box,
    camera,
    chrome,
    glow,
    graphite,
    light,
    line,
    luminous,
    matte,
    paint,
    scene,
    steel,
    trace,
)

from kinetics import (
    arrangement_masks,
    check_clock,
    current_bar,
    drum_notes,
    echoes,
    passage,
    point,
    step,
    tension,
    voice,
)


def disc(x, y, z, r, d, mat, bevel=0.02):
    bpy.ops.mesh.primitive_cylinder_add(
        vertices=128, radius=r, depth=d, location=(x, y, z)
    )
    obj = bpy.context.object
    obj.data.materials.append(mat)
    mod = obj.modifiers.new("Polished rim", "BEVEL")
    mod.width = bevel
    mod.segments = 4
    bpy.ops.object.modifier_apply(modifier=mod.name)
    return obj


def dials(score):
    light((0, 4, 5), (10, 2.5), (0.62, 0.76, 1), 0.64)
    light((-2, 6, 1.3), (5, 0.65), (1, 0.64, 0.36), 1.1)
    faces = []
    for x, hue in zip((-3.88, 0, 3.88), (COPPER, GOLD, ICE)):
        disc(x, 0, -0.2, 1.876, 0.47, steel, 0.075)
        disc(x, 0, -0.058, 1.892, 0.045, chrome, 0.012)
        disc(x, 0, 0.054, 1.81, 0.13, chrome, 0.026)
        disc(x, 0, 0.122, 1.745, 0.08, matte, 0.034)
        disc(x, 0, 0.145, 1.083, 0.16, graphite, 0.057)
        disc(x, 0, 0.223, 1.008, 0.042, chrome, 0.018)
        disc(x, 0, 0.245, 0.95, 0.072, matte, 0.028)
        for index in range(64):
            theta = tau * index / 64
            a, b = point(index / 4, 1.582)
            box(
                (x + a, b, 0.176),
                (0.03, 0.214 if index % 4 == 0 else 0.096, 0.028),
                chrome,
                0.007,
            ).rotation_euler.z = -theta
        marks = []
        for j in range(16):
            a, b = point(j, 1.318)
            pad = box((x + a, b, 0.213), (0.362, 0.306, 0.157), graphite, 0.058)
            pad.rotation_euler.z = -tau * j / 16
            diode = glow((x + a, b, 0.289), (0.28, 0.223, 0.05), hue, 0.35, 0.021)
            diode.rotation_euler.z = pad.rotation_euler.z
            marks.append(diode)
        ring = np.linspace(0, tau, 121)
        halo = line(
            np.column_stack(
                [
                    x + 0.805 * np.sin(ring),
                    0.805 * np.cos(ring),
                    np.full_like(ring, 0.289),
                ]
            ),
            0.024,
            luminous,
            hue,
        )
        hand = glow((x, 0.456, 0.324), (0.063, 1.16, 0.052), WHITE, 0.92)
        disc(x, 0, 0.341, 0.348, 0.177, chrome, 0.039)
        hub = disc(x, 0, 0.437, 0.218, 0.037, luminous, 0.012)
        faces.append((x, hue, marks, halo, hand, hub))

    def pose(f):
        t = passage(f)
        camera(0.132 * cos(pi * t), 0.765 + 0.614 * t, 14.82 - 0.68 * sin(t * pi))
        for k, (x, hue, marks, halo, hand, hub) in enumerate(faces):
            values = score[f // 42][k]
            s = (f % 42) * 16 / 42
            j = step(f)
            power = 0
            for tick, (v, offset) in enumerate(values):
                elapsed = (s - tick - offset) * 42 / 16
                if -0.5 <= elapsed < 3:
                    power = max(power, v * exp(-0.55 * max(0, elapsed)))
            for tick, mark in enumerate(marks):
                v, offset = values[tick]
                a, b = point(tick + offset, 1.318)
                mark.location.x = x + a
                mark.location.y = b
                mark.rotation_euler.z = -tau * (tick + offset) / 16
                paint(mark, hue, 0.014 + (1.35 if tick == j else 0.69) * v)
            paint(hub, hue, 0.055 + power)
            paint(halo, hue, 0.025 + 0.69 * power)
            a, b = point(s, 0.53)
            hand.rotation_euler.z = -tau * s / 16
            hand.location.x = x + a
            hand.location.y = b

    return pose


def build(number, base):
    music = base / "music"
    score = json.loads((music / "score.json").read_text())
    check_clock(score)
    tracks = score["tracks"]
    if number == "05":
        return dials(drum_notes(tracks))
    if number == "06":
        return bass(tracks)
    if number == "07":
        return throws(tracks, score["throws"])
    if number == "08":
        return arrangement(tracks)
    raise ValueError(number)


def bass(tracks):
    drive = tension(tracks["reese"]["notes"])
    x = np.linspace(-5.24, 5.24, 241)
    wires = []
    light((0, -5, 2.1), (8, 0.55), (0.39, 0.72, 0.87), 0.94)
    for strand, col in enumerate((TEAL, ICE)):
        for i in range(9):
            v = (i - 4) / 4
            obj = line(
                np.zeros((len(x), 3)),
                0.023 if i % 2 == 0 else 0.045,
                luminous if i % 2 == 0 else chrome,
                col,
                0.4,
            )
            wires.append((strand, v, i, obj, col))
    tube = [(-5.77, 0, 0), (5.77, 0, 0)]
    line(tube, 0.187, chrome)
    core = line([(-5.77, -0.159, 0.052), (5.77, -0.159, 0.052)], 0.063, luminous, WHITE)
    rings = []
    theta = np.linspace(0, tau, 75)
    for sign in (-1, 1):
        for i in range(7):
            radius = 0.31 + 0.044 * i
            path = np.column_stack(
                [
                    np.full_like(theta, sign * (5.27 + i * 0.083)),
                    radius * np.cos(theta),
                    radius * np.sin(theta),
                ]
            )
            line(path, 0.051, steel if i % 2 else chrome)
    for pos in np.linspace(-4.94, 4.94, 17):
        path = np.column_stack(
            [np.full_like(theta, pos), 0.198 * np.cos(theta), 0.198 * np.sin(theta)]
        )
        rings.append(line(path, 0.014, luminous, WHITE))

    def pose(f):
        t = passage(f)
        camera(
            -0.515 + 1.03 * t, 0.205 + 0.106 * sin(pi * t), 14.76 - 0.63 * sin(pi * t)
        )
        sub, _, _ = voice(tracks["sub"]["notes"], f)
        vol, key, age = drive[f]
        paint(core, WHITE, 0.035 + sub * 0.81)
        for i, light_band in enumerate(rings):
            paint(
                light_band,
                WHITE,
                0.014 + sub * (0.22 + 0.53 * cos(i * 0.44 - f * 0.29) ** 4),
            )
        turns = 2.2 + 1.12 * 2 ** ((key - 31) / 12) if key else 2.2
        pos = (x + 5.24) / 10.48
        gate = np.sin(pos * pi) ** 0.54
        for strand, v, i, obj, col in wires:
            phase = tau * (turns * pos - f / 82) + strand * pi + 0.38 * v
            phase = phase + 0.35 * np.cos(pos * tau - f / 24)
            expansion = 0.74 + 0.23 * np.cos(tau * (x * 0.095 - f / 42))
            r = 0.265 + gate * (0.075 + vol * expansion * (1.55 + 0.24 * v))
            r += 0.19 * vol * np.exp(-np.square((pos - age * 1.14) * 4.8))
            trace(obj, np.column_stack([x, r * np.cos(phase), r * np.sin(phase)]))
            if i % 2 == 0:
                paint(obj, col, 0.012 + (0.18 + 0.49 * abs(v)) * vol)

    return pose


def throws(tracks, selected):
    notes = echoes(tracks["keys"]["notes"], selected)
    hue = [PINK, VIOLET, VIOLET, VIOLET, VIOLET]
    levels = [1, 0.9, 0.5, 0.3, 0.15]
    plates = []
    rollers = []
    light((0, -6, 2.5), (6, 0.57), (0.73, 0.55, 0.77), 0.85)
    for sign in (-1, 1):
        x = sign * 5.39
        disc(x, 0, 0, 0.434, 3.81, steel, 0.087)
        for z in (-1.9, -1.72, 1.72, 1.9):
            disc(x, 0, z, 0.497, 0.115, chrome, 0.046)
        for j in range(16):
            pin = box((x, 0, 0), (0.045, 0.048, 3.4), chrome, 0.016)
            rollers.append((x, j, pin))
    for j in range(5):
        z = 1.32 - j * 0.66
        box((0, 0.11, z), (10.8, 0.35, 0.635), graphite, 0.079)
        for dz in (-0.27, 0.27):
            box((0, -0.08, z + dz), (10.2, 0.042, 0.037), chrome, 0.011)
        glow((0, -0.086, z), (10.18, 0.013, 0.017), hue[j], 0.064, 0.004)
    for at, length, pitch, j in notes:
        width = length * 1.16
        z = 1.32 - j * 0.66 + (pitch - 72) * 0.01
        depth = 0.344 - 0.029 * j
        backing = box((0, -0.167, z), (width, 0.175, depth), chrome, 0.042)
        face = glow(
            (0, -0.245, z), (width - 0.038, 0.077, depth - 0.05), hue[j], 0.58, 0.033
        )
        plates.append((at, length, j, backing, face))
    for z in (-1.925, 1.925):
        box((0, -0.006, z), (10.42, 0.36, 0.164), steel, 0.053)
        for i in range(-16, 17):
            box(
                (i * 0.295, -0.19, z),
                (0.035, 0.044, 0.139 if i % 4 == 0 else 0.059),
                chrome,
                0.015,
            )
        box((0, -0.267, z), (0.39, 0.45, 0.249), chrome, 0.07)
    marks = []
    for i in range(36):
        marks.append(
            box(
                (0, -0.095, 0),
                (0.019, 0.024, 3.14 if i % 4 == 0 else 0.108),
                steel,
                0.007,
            )
        )
    prints = []
    for i in range(4):
        for j in range(7):
            reply = glow((0, -0.236, -1.776), (0.126, 0.061, 0.122), GOLD, 0.42, 0.022)
            prints.append((reply, 135 + 8 * i, j))
    needle = glow((0, -0.426, 0), (0.039, 0.04, 3.74), WHITE, 0.88)

    def pose(f):
        t = passage(f)
        beat = 128 + f / 10.5
        camera(0.347 - 0.694 * t, 0.179 - 0.28 * t, 14.69 - 1.45 * sin(pi * t))
        power = 0
        for x, j, pin in rollers:
            angle = tau * j / 16 - 1.18 * beat / 0.441
            pin.location.x = x + 0.433 * sin(angle)
            pin.location.y = -0.433 * cos(angle)
            pin.rotation_euler.z = angle
        for i, mark in enumerate(marks):
            x = 1.18 * ((i / 4 - beat + 4.5) % 9 - 4.5)
            mark.location.x = x
            mark.location.z = 0 if i % 4 == 0 else 1.645
            mark.hide_render = abs(x) > 4.99
        for reply, at, j in prints:
            x = 1.18 * (at - beat + (j + 0.5) / 7)
            reply.location.x = x
            reply.hide_render = abs(x) > 4.94
            reply.scale.z = (8 - j) / 6
            paint(reply, GOLD, 0.24 + exp(-abs(x) * 4))
        for at, length, j, backing, face in plates:
            delta = at - beat
            x = 1.18 * (delta + length * 0.5)
            edge = min(1.0, max(0.002, (4.96 - abs(x)) / 0.42))
            hit = exp(-3.9 * abs(delta)) if delta < 0.05 else 0
            power = max(power, hit)
            for obj in (backing, face):
                obj.hide_render = abs(x) > 4.96
                obj.location.x = x
                obj.scale.x = edge
                obj.scale.z = edge * (1 + 0.25 * hit)
            paint(face, hue[j], edge * (0.81 * levels[j] + hit * 1.47))
        paint(needle, WHITE, 0.29 + power)

    return pose


def arrangement(tracks):
    levels = arrangement_masks(tracks)
    colours = {
        "kick": COPPER,
        "snare": GOLD,
        "tops": ICE,
        "sub": SILVER,
        "reese": TEAL,
        "keys": PINK,
    }
    animate = []

    def position(bar):
        return (bar - 63.5) * 0.087 + (bar // 8 - 7.5) * 0.074

    light((0, 4, 4), (12, 1.9), (0.77, 0.85, 1), 0.87)
    light((0, -6, 2), (8, 0.44), (0.46, 0.66, 1), 0.73)
    for group in range(16):
        x = position(group * 8 + 3.5)
        box((x, 0, -0.396), (0.742, 3.69, 0.189), steel, 0.064)
        box((x, 0, -0.31), (0.722, 3.53, 0.117), graphite, 0.053)
        for y in (-1.71, 1.71):
            glow(
                (x, y, -0.221),
                (0.66, 0.046, 0.052),
                WHITE,
                0.12 if group not in (10, 11) else 0.85,
            )
    for r, (stem, colour) in enumerate(colours.items()):
        y = 1.35 - r * 0.54
        maximum = max(levels[stem])
        for bar, level in enumerate(levels[stem]):
            if level <= 0:
                continue
            h = 0.073 + 0.89 * (level / maximum) ** 0.47
            x = position(bar)
            obj = box((x, y, -0.25 + h * 0.5), (0.082, 0.481, 1), steel, 0.015)
            obj.scale.z = h
            cap = glow(
                (x, y, h - 0.247), (0.079, 0.468, 0.048), colour, 0.089 + 0.22 * h
            )
            if 84 <= bar < 92:
                animate.append((bar, colour, obj, cap, h))
    cursor = glow((0, 0, 0.963), (0.042, 3.84, 0.049), WHITE, 0.88)

    def pose(f):
        t = passage(f)
        near = sin(pi * t)
        bar = current_bar(f)
        camera(0.164 - 0.325 * t, 1.034 - 0.485 * near, 16.04 - 5.81 * near)
        scene.camera.location.x += 2.126 * near
        cursor.location.x = position(bar) + 0.087 * (f % 42 / 42 - 0.5)
        power = exp(-0.28 * (f % 10.5))
        paint(cursor, WHITE, 0.7 + 0.82 * power)
        for idx, col, obj, cap, h in animate:
            amount = exp(-1.1 * abs(idx + 0.5 - (84 + f / 42)))
            body = h + 0.253 * amount * (0.74 + 0.26 * power)
            obj.scale.z = body
            obj.location.z = -0.25 + body * 0.5
            cap.location.z = body - 0.247
            paint(cap, col, 0.24 + 0.24 * h + amount)

    return pose
