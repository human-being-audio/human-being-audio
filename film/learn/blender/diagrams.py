# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Three synchronized listening states per instrument."""

import json
from math import cos, pi, sin

import numpy as np

from measure import grid, harmonics, history, read, wave_pair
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
    line,
    luminous,
    matte,
    paint,
    steel,
    trace,
)
from stage import light as panel


def drums(directory):
    score = json.loads((directory / "timing.json").read_text())
    panel((-2, 3.7, 5.6), (10, 2.4), (0.65, 0.78, 1), 0.64)
    panel((-4, 5, 2), (7, 0.5), (0.88, 0.65, 0.35), 0.7)
    pads = []
    hues = [COPPER, GOLD, ICE, TEAL]
    box((0, 0, -0.23), (11.34, 4.17, 0.4), graphite, 0.12)
    box((0, 0, -0.035), (11.11, 3.96, 0.08), matte)
    positions = [(index - 7.5) * 0.652 + (index // 4 - 1.5) * 0.16 for index in range(16)]
    for k in range(4):
        x = (k - 1.5) * 2.768
        box((x, 0, 0.022), (2.66, 3.31, 0.064), graphite, 0.028)
        for side in (-1, 1):
            box((x, side * 1.925, 0.04), (2.58, 0.018, 0.025), chrome, 0.007)
    for i, x in enumerate(positions):
        box((x, 1.76, 0.04), (0.55, 0.08, 0.052), chrome)
        glow(
            (x, -1.78, 0.04),
            (0.33 if i % 4 == 0 else 0.08, 0.046, 0.04),
            SILVER,
            0.57 if i % 4 == 0 else 0.08,
        )
        for lane in range(4):
            y = (1.5 - lane) * 0.78
            box((x, y, 0.052), (0.606, 0.735, 0.1), graphite, 0.046)
            pad = box((x, y, 0.105), (0.546, 0.65, 0.25), steel, 0.046)
            light = glow((x, y, 0.245), (0.459, 0.56, 0.045), hues[lane], 0.1, 0.02)
            pads.append((i, lane, pad, light))
    cursor = glow((0, 1.755, 0.12), (0.55, 0.105, 0.11), WHITE, 1)
    pointer = glow((0, -1.76, 0.12), (0.55, 0.105, 0.11), WHITE, 1)

    def animate(index, frame):
        t = frame / 167
        camera(0.064 * cos(pi * (t + index)), 0.92 + 0.33 * t, 14.85 - 0.58 * t)
        values, step = grid(score["abc"[index]], frame)
        cursor.location.x = pointer.location.x = positions[step]
        for i, lane, pad, light in pads:
            v = values[lane, i]
            hit = i == step
            z = 0.037 + v * 0.17 - (0.09 if hit and v else 0)
            pad.location.z = z
            light.location.z = z + 0.141
            light.scale.x = light.scale.y = 0.11 + 0.89 * v if v else 0.82
            paint(
                light,
                hues[lane] if v else SILVER,
                (1.4 if hit else 0.66) * v * v if v else (0.046 if hit else 0.009),
            )

    return animate


def create(slug, directory):
    if slug == "cutline":
        return drums(directory)
    samples = np.stack([read(directory / f"{letter}.wav") for letter in "abc"])
    if slug == "pole-field":
        return peaks(np.stack([harmonics(x) for x in samples]))
    if slug == "tract-form":
        return layers(np.stack([harmonics(x) for x in samples]))
    if slug == "lumenverb":
        return room(
            samples[0],
            np.stack([read(directory / f"{letter}-wet.wav") for letter in "abc"]),
        )
    raise ValueError(slug)


def peaks(partials):
    # The envelope follows local maxima, while each column shows an unsmoothed band.
    db = 20 * np.log10(np.maximum(partials, 1e-6))
    levels = np.clip((db + 63) / 45, 0, 1)
    bars = []
    x = np.linspace(-5.16, 5.16, 48)
    box((0, 0, -1.65), (11.18, 1.12, 0.26), graphite, 0.08)
    box((0, 0, -1.52), (11.05, 0.96, 0.05), chrome, 0.024)
    panel((0, -6, -1.3), (8, 1.02), (0.6, 0.68, 1), 0.42)
    panel((0, -6, 2.8), (8, 0.4), (0.58, 0.6, 1), 0.4)
    for j, pos in enumerate(x):
        box((pos, 0, -1.48), (0.213, 0.75, 0.1), matte, 0.015)
        body = box((pos, 0, 0), (0.166, 0.523, 1), steel, 0.026)
        spine = glow((pos, -0.267, 0), (0.032, 0.012, 1), PINK, 0.2, 0.006)
        cap = glow((pos, 0, 0), (0.172, 0.528, 0.068), PINK)
        glow(
            (pos, -0.565, -1.622),
            (0.047, 0.02, 0.084 if j % 4 == 0 else 0.034),
            SILVER,
            0.5 if j % 4 == 0 else 0.11,
        )
        bars.append((body, spine, cap))
    samples = np.linspace(0, 47, 235)
    distance = np.square(np.arange(48)[None, :] - samples[:, None])
    window = np.exp(-np.square(np.arange(-8, 9) / 4.5))
    contour = line(np.zeros((len(samples), 3)), 0.031, luminous, PINK)

    def animate(index, frame):
        t = frame / 167
        camera(
            0.165 * cos(pi * (index + t)),
            0.203 + 0.052 * sin(2 * pi * t),
            14.84 - 0.84 * t,
        )
        row = levels[index, frame]
        for level, (body, spine, cap) in zip(row, bars, strict=True):
            h = 0.09 + 2.86 * level
            body.scale.z = spine.scale.z = h
            body.location.z = spine.location.z = -1.43 + 0.5 * h
            cap.location.z = -1.43 + h
            hue = tuple(np.array(VIOLET) * (1 - level) + np.array(PINK) * level)
            paint(spine, hue, 0.038 + 0.45 * level**2)
            paint(cap, hue, 0.09 + 0.97 * level**2)
        top = np.max(row[None, :] - 0.047 * distance, axis=1)
        top = np.convolve(np.pad(top, 8, mode="edge"), window / window.sum(), mode="valid")
        points = np.column_stack(
            (
                samples * (10.32 / 47) - 5.16,
                np.full_like(samples, -0.07),
                -1.05 + 2.86 * top,
            )
        )
        trace(contour, points)

    return animate


def layers(partials):
    low, upper = wave_pair(partials)
    x = np.linspace(-5.12, 5.12, low.shape[-1])
    wires = []
    for center, hue in [(-0.94, SILVER), (0.94, TEAL)]:
        for side in (-1, 1):
            box((side * 5.43, 0.075, center), (0.25, 0.76, 0.98), graphite, 0.11)
            box((side * 5.27, 0.075, center), (0.11, 0.68, 0.67), chrome, 0.045)
            box((side * 5.18, 0.075, center), (0.105, 0.58, 0.47), steel, 0.041)
            glow((side * 5.126, 0.049, center), (0.055, 0.4, 0.223), hue)
            for d in (-1, 1):
                glow(
                    (side * 5.43, -0.308, center + d * 0.285),
                    (0.103, 0.023, 0.039),
                    hue,
                    0.48,
                )
        box((0, 0.34, center), (10.41, 0.032, 0.024), steel, 0.007)
        for k in range(-15, 16):
            glow(
                (k * 0.32, 0.319, center),
                (0.012, 0.012, 0.13 if k % 4 == 0 else 0.07),
                SILVER,
                0.095,
                0.004,
            )
        core = line(np.zeros((len(x), 3)), 0.048, chrome)
        halo = line(np.zeros((len(x), 3)), 0.026, luminous, hue)
        trails = [line(np.zeros((len(x), 3)), 0.012, luminous, hue) for _ in range(5)]
        wires.append((center, hue, core, halo, trails))

    def animate(index, frame):
        t = frame / 167
        camera(0.187 * cos(pi * (index + t)), 0.218 - 0.117 * t, 14.6 - 0.51 * t)
        for (z, hue, core, halo, trails), wave in zip(wires, (low, upper), strict=True):
            row = wave[index, frame]
            pos = np.column_stack((x, np.zeros_like(x), z + row * 0.754))
            trace(core, pos)
            trace(halo, pos + np.array([0.0, -0.045, 0.008]))
            paint(halo, hue, 0.07 + 0.91 * np.max(abs(row)))
            for n, trail in enumerate(trails):
                age = n + 1
                pos[:, 1] = age * 0.142
                pos[:, 2] = z + wave[index, max(0, frame - age)] * 0.754
                trace(trail, pos)
                paint(trail, hue, (0.021 + 0.25 * np.max(abs(row))) * (0.69**age))

    return animate


def room(dry_audio, wet_audio):
    def meter(audio):
        rms = np.sqrt((audio**2).reshape(-1, 168, 1600, 2).mean(axis=(2, 3)))
        return np.clip((20 * np.log10(np.maximum(rms, 1e-6)) + 58) / 43, 0, 1)

    dry_level = meter(dry_audio)[0]
    wet_level = meter(wet_audio)
    box((0, 0, -1.36), (11.32, 2.58, 0.23), graphite, 0.105)
    box((0, 0, -1.244), (11.02, 2.36, 0.036), steel, 0.014)
    panel((0, -6, 2.8), (8, 1.02), (0.52, 0.65, 0.92), 0.33)
    angles = np.linspace(0, 2 * pi, 73)
    y = 0.915 * np.sign(np.cos(angles)) * abs(np.cos(angles)) ** 0.31
    z = 1.12 * np.sign(np.sin(angles)) * abs(np.sin(angles)) ** 0.31
    ports = []
    for x in [-5.44, 5.44]:
        line(np.column_stack((np.full_like(y, x), y * 1.15, z * 1.1)), 0.069, chrome)
    for j, x in enumerate(np.linspace(-5.07, 5.07, 42)):
        path = np.column_stack((np.full_like(y, x), y, z))
        line(path, 0.025, graphite)
        frame = line(
            np.column_stack((np.full_like(y, x), y * 0.94, z * 0.95)),
            0.025,
            luminous,
            ICE,
        )
        source = glow((x, 0, 0), (0.136, 0.25, 1), WHITE)
        ports.append((frame, source))
        glow(
            (x, -1.295, -1.356),
            (0.044, 0.012, 0.088 if j % 3 == 0 else 0.04),
            SILVER,
            0.17,
        )
    for x in (-5.23, 5.23):
        for side in (-1, 1):
            box((x, 0.9 * side, -1.185), (0.18, 0.18, 0.095), chrome)

    def animate(index, frame):
        t = frame / 167
        camera(-0.45 + 0.24 * t, 0.285 + 0.054 * sin(pi * t), 15.19 - 1.25 * t)
        a = history(dry_level, frame, 42)
        b = history(wet_level[index], frame, 42)
        for dry, wet, (arch, source) in zip(a, b, ports, strict=True):
            source.scale.z = 0.04 + 1.9 * dry
            paint(source, WHITE, 0.034 + 0.84 * dry)
            arch.scale.z = 0.035 + 1.08 * wet
            paint(arch, ICE, 0.002 + 1.04 * wet**1.96)

    return animate
