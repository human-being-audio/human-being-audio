"""Six four-bar choreographies for the machined Signal Matter resonator."""

from math import cos, exp, pi, sin, tau

FAMILIES = ("pulse", "orbit", "fold", "bloom", "flare", "drift")


def camera(family, frame):
    t = frame / 167
    q = t * t * (3 - 2 * t)
    az, sweep, rise, radius, roll = {
        "pulse": (0.35, 0.93, 0.48, 14, -0.47),
        "orbit": (-1.1, 1.6, 0.78, 17, 0.28),
        "fold": (-0.86, 1.4, -0.19, 17, -0.6),
        "bloom": (-0.6, 0.9, 1.08, 19, -0.7),
        "flare": (0.5, -0.7, 0.14, 17, 0.35),
        "drift": (1.3, -1.45, 0.4, 18, 0.71),
    }[family]
    a = az + sweep * q
    pitch = rise * (0.58 + 0.42 * q)
    d = 6 + (radius - 6) * (t**1.35)
    center = (0, 0, 0)
    eye = (sin(a) * cos(pitch) * d, -cos(a) * cos(pitch) * d, d * sin(pitch))
    return eye, center, roll * (1 - 1.4 * q), d - (2.0 - 1.2 * q)


def form(family, frame, index):
    t = frame / 168
    u = index / 73
    x = (index - 36) * 0.135
    a = u * tau
    b = frame / 10.5
    beat = exp(-3.6 * (b % 1)) + 0.968 * exp(-22 * (1 - b % 1))
    phase = tau * 2 * t
    amp = 0.075 + 0.92 * exp(-3 * (1 - cos(3 * a - phase * 2))) * (0.38 + 0.61 * beat)
    twist = 0.3 * x + phase
    if family in ("pulse", "orbit", "bloom"):
        wave = cos(4 * a - phase)
        r = 2.52
        h = 0
        p = 1 + 0.18 * wave
        if family == "pulse":
            r = 1.92 + 0.38 * beat
            p = 0.6 + 0.16 * beat + 0.14 * cos(8 * a - 2 * phase)
            amp = 0.08 + 0.85 * exp(-2 * (1 - cos(6 * a - phase * 3))) * (0.38 + 0.61 * beat)
        if family == "orbit":
            h = 0.88 * sin(2 * a - phase)
            p = 0.75 + 0.23 * wave + 0.16 * beat
        if family == "bloom":
            p = 1.1 + 0.64 * cos(7 * a - phase) + 0.16 * beat
            h = 0.2 * sin(a * 7 - phase)
        return (r * cos(a), r * sin(a), h), (twist, 0, a + pi / 2), (1, p, p), amp
    if family == "fold":
        p = 0.54 + 0.24 * beat + 0.125 * sin(x * 2 - phase)
        return (x, 0, 0), (twist, 0, 0), (1, p, 2 + 0.25 * beat), amp
    if family == "flare":
        p = 1.55 + 0.16 * cos(3 * a - phase) + 0.33 * beat
        return (x * 0.85, 0, 0), (0.67 * x + 0.8 * phase, 0, 0), (0.76, 0.43, p), amp
    if family == "drift":
        p = 0.76 + 0.18 * beat + 0.33 * sin(a * 2 + phase)
        return (
            (x, p * cos(twist * 3), p * sin(twist * 3)),
            (twist, 0, 0),
            (1, p, p * 1.15),
            amp,
        )
    raise ValueError(family)
