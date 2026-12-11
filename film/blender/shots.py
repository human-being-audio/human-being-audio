"""Frame-accurate choreography shared by the scene builder and motion tests."""

from math import cos, exp, pi, sin

FRAMES = {"hook": 168, "rise": 168, "drop": 168, "tunnel": 84}
CLIPS = tuple(FRAMES)
RIBS = 73


def camera(clip, frame):
    t = frame / (FRAMES[clip] - 1)
    ease = t * t * (3 - 2 * t)
    if clip == "hook":
        turn = 0.58 + ease * 0.98
        dist = 6.75 + 15.6 * t**1.5
        x = -4.5 + ease * 4.5
        up = 1.4 + 1.4 * sin(pi * t)
        pos = (x - cos(turn) * dist, -sin(turn) * dist, up)
        return pos, (x, 0, 0), -0.49 + 0.66 * t, dist - 0.7, 1.8 + 2 * t
    if clip == "rise":
        x = -4.1 + 7 * t
        return (
            (x - 1.55, -3.8 - 1.6 * cos(t * 4), 1.55),
            (x, 0.1, 0.3),
            0.34 - 0.95 * t,
            3.25 + 1.45 * cos(t * 4),
            1.6,
        )
    if clip == "tunnel":
        x = -8.25 + 13.9 * (0.59 * t + 0.41 * (t**2))
        return (
            (x, 0.15 * cos(7 * t), 0.14 * sin(7 * t)),
            (x + 3, 0, 0),
            0.3 + pi * t,
            2.25,
            1.9,
        )
    turn = 2.44 - 1.74 * ease
    dist = 11 + 9 * t
    return (
        (-dist * cos(turn), -dist * sin(turn), 3.8 - 6 * t),
        (0, 0, 0),
        0.46 - 0.78 * t,
        dist - 0.35,
        3,
    )


def rib(clip, frame, index):
    x = (index - (RIBS - 1) / 2) * 0.159
    t = frame / (FRAMES[clip] - 1)
    beat = frame / 10.5
    strike = exp(-3.1 * (beat % 1)) + 0.955 * exp(-9 * (1 - beat % 1))
    phase = x * 1.32 - t * pi * (4 if clip == "rise" else 6)
    wave = cos(phase) * 0.68 + sin(phase * 2.33 - t * 3) * 0.32
    energy = min(
        1, exp(-1.65 * (1 - sin(phase * 1.12 - pi * t * 4))) * (0.55 + 0.45 * strike)
    )
    radius = 1.28 + wave * 0.55 + strike * 0.22
    y = 0.32 * sin(phase * 0.74)
    z = 0.41 * cos(phase * 0.86)
    if clip == "rise":
        radius = 1.16 + wave * (0.24 + 0.5 * t) + 0.15 * strike
    if clip == "tunnel":
        y *= 0.6
        z *= 0.6
        radius = 0.95 + 0.18 * wave + 0.17 * strike
    if clip == "drop":
        z *= 1.9
        radius += 0.37 * energy
    return x, y, z, radius, energy
