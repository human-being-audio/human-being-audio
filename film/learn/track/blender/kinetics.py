# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Time in the eight-bar performance, or across the complete arrangement."""

from math import cos, sin, tau

FRAMES = 336


def check_clock(score):
    if score["bpm"] != 1200 / 7:
        raise ValueError("Recalculate frame timing before changing the 1200/7 tempo")
    if score["bars"] != 128:
        raise ValueError("This arrangement fits 128 bars")


def step(f):
    return int((f % 42 + 0.5) * 16 / 42)


def point(s, radius):
    return radius * sin(tau * s / 16), radius * cos(tau * s / 16)


def passage(f):
    return 0.5 - 0.5 * cos(tau * 0.5 * f / (FRAMES - 1))


def current_bar(f):
    return 84 + f // 42


def arrangement_masks(tracks):
    result = {}
    for track in tracks.values():
        values = result.setdefault(track["stem"], [0.0] * 128)
        for at, duration, _, vel in track["notes"]:
            if not 0 <= at < 512:
                raise ValueError("Use a 128-bar score")
            for bar in range(int(at // 4), min(int((at + duration) // 4) + 1, 128)):
                gate = min(4 * bar + 4, at + duration) - max(4 * bar, at)
                values[bar] += vel * gate
    return result


def drum_notes(tracks):
    rows = ("kick", "snare", "tops")
    notes = [[[(0.0, 0.0) for _ in range(16)] for _ in rows] for _ in range(8)]
    for track in tracks.values():
        if track["stem"] not in rows:
            continue
        lane = rows.index(track["stem"])
        for start, _, _, velocity in track["notes"]:
            s = (start - 128) * 4
            i = round(s)
            if not 0 <= i < 128:
                continue
            row = notes[i // 16][lane]
            row[i % 16] = max(row[i % 16], (velocity / 127, s - i))
    return notes


def voice(notes, f):
    beat = 128 + (f + 0.5) / 10.5
    for start, duration, pitch, velocity in notes:
        if start <= beat < start + duration:
            return velocity / 127, pitch, beat - start
    return 0, 0, 0


def tension(notes):
    level, pitch, _ = voice(notes, 0)
    result = []
    for f in range(FRAMES):
        target, key, age = voice(notes, f)
        level += (0.63 if target > level else 0.28) * (target - level)
        if key:
            pitch += 0.31 * (key - pitch)
        result.append((level, pitch, age))
    return result


def echoes(notes, throws):
    for start, duration, pitch, _ in notes:
        if not 128 <= start < 160:
            continue
        for repeat in range(5 if start in throws else 1):
            at = start + 1.125 * repeat
            yield at, duration, pitch, repeat
