"""The Peak Mantle film's landscapes as numbers, taken from the recordings: scene.py draws them in Blender.

    W=<work folder> python peak-mantle/land.py [shot ...]

Rows are time, columns are 24 ear-like bands. Writes land/<shot>.npz with H (rod height), G (glow), ceil (the glass's
height, below 0 where there is none) and bed (how far the whole field is pushed down), one of each a frame."""

import json
import os
import subprocess
import sys
from pathlib import Path

import numpy as np

W = Path(os.environ["W"])
SR, FPS, BAR = 48000, 30, 67200
BANDS, ROWS = 24, 72
TILT = 4.2  # the top band is drawn this much taller than the bottom one, or the lows would be all there is to see
CEILING = 3.3
TEAL, GREEN = np.array([0.10, 0.78, 0.74]), np.array([0.30, 0.80, 0.34])
ORANGE, WHITE = np.array([1.0, 0.27, 0.035]), np.array([0.75, 0.83, 0.95])
cues = {c["id"]: c for c in json.loads((W / "voice/cues.json").read_text())}


def read(name):
    raw = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", str(W / name), "-ar", str(SR), "-ac", "2", "-f", "f32le", "-"],
        capture_output=True,
        check=True,
    ).stdout
    return np.frombuffer(raw, "f4").reshape(-1, 2).astype(float)


def said(cue, word):
    """When a cue says a word, in seconds from the cue's start."""
    return next(a for w, a, _ in cues[cue]["words"] if w.strip(".,:;?").lower() == word)


def length(cue, rest):
    return int(FPS * (cues[cue]["dur"] + rest))


def bark(hz):
    return 13 * np.arctan(0.00076 * hz) + 3.5 * np.arctan((hz / 7500) ** 2)


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def bands(x, hop=SR // FPS, win=2048):
    x = np.concatenate([np.zeros(win // 2), x.mean(1), np.zeros(win)])
    band = np.clip((bark(np.maximum(np.fft.rfftfreq(win, 1 / SR), 20)) / 24.2 * BANDS).astype(int), 0, BANDS - 1)
    window = np.hanning(win)
    starts = range(0, (len(x) - win) // hop * hop, hop)
    power = np.stack([np.abs(np.fft.rfft(x[i : i + win] * window)) ** 2 for i in starts])
    return np.stack([np.sqrt(power[:, band == k].sum(1)) for k in range(BANDS)], 1)


def loudest(x):
    return np.percentile(bands(x) * np.linspace(1, TILT, BANDS), 99.6)


def heights(x, ref):
    return np.clip(bands(x) * np.linspace(1, TILT, BANDS) / ref, 0, 1.25) ** 0.62 * 3.0


def tint(amount, colour):
    return amount[..., None] * colour


def save(name, rods, glow, ceiling=-1.0, bed=0.0, **extra):
    frames = len(rods)
    (W / "land").mkdir(exist_ok=True)
    np.savez_compressed(
        W / f"land/{name}.npz",
        H=rods.astype("f4"),
        G=glow.astype("f4"),
        ceil=np.broadcast_to(ceiling, frames).astype("f4"),
        bed=np.broadcast_to(bed, frames).astype("f4"),
        **extra,
    )
    print(name, rods.shape, f"{frames / FPS:.2f} s, tallest {rods.max():.2f}")


def running(name, x, seconds, ref):
    """The sound as it plays: row 0 is now, and older rows move away."""
    field = np.concatenate([np.zeros((ROWS, BANDS)), heights(x, ref)])
    still = np.zeros((ROWS, BANDS))
    rods = np.stack(
        [field[ROWS + f - np.arange(ROWS)] if ROWS + f < len(field) else still for f in range(FPS * seconds)]
    )
    age = np.exp(-np.arange(ROWS) / 9.0)[None, :, None]
    hot = np.clip((rods - 1.55) / 1.3, 0, 1)
    save(name, rods, tint(hot * (0.35 + 1.5 * age), ORANGE) + tint(age * np.clip(rods / 3, 0, 1) * 0.10, WHITE))


def loop():
    """Two and a half seconds of the drum loop, standing still, and how much each rod belongs to a spike."""
    drums = read("stems/t-drums.wav")[: 4 * BAR]
    field = heights(drums, loudest(drums))[2 : 2 + ROWS]
    row = field.max(1)
    peaks = [i for i in range(1, ROWS - 1) if row[i] >= row[i - 1] and row[i] > row[i + 1] and row[i] > 2.0]
    near = np.exp(-(np.min([np.abs(np.arange(ROWS) - i) for i in peaks], 0) ** 2) / 1.6)[:, None]
    return field, np.clip((field - 1.45) / 0.9, 0, 1) * near, 1 - np.clip(near * 1.4, 0, 1)


def empty(frames, columns=BANDS):
    return np.zeros((frames, ROWS, columns)), np.zeros((frames, ROWS, columns, 3))


def why1():
    """Spikes, then low ground, then the ceiling, each lit as the narration names it."""
    field, tall, low = loop()
    rods, glow = empty(length("why1", 0.7))
    ceiling = np.zeros(len(rods))
    picture, spikes, ground, top = (said("why1", w) for w in ("picture", "spikes", "low", "ceiling"))
    for f in range(len(rods)):
        t = f / FPS
        rods[f] = 0.05 + field * smooth(0, 1, (t - picture + 1.0) * 0.8 - np.abs(np.arange(ROWS) - 20)[:, None] / 90)
        hot = smooth(spikes - 0.35, spikes + 0.4, t) * (1 - 0.75 * smooth(ground - 0.2, ground + 0.5, t))
        pale = smooth(ground - 0.1, ground + 0.7, t) * (1 - smooth(top - 1.2, top, t))
        glow[f] = tint(tall * hot * 1.7, ORANGE) + tint(low * np.clip(field / 1.4, 0.12, 1) * pale * 0.16, WHITE)
        ceiling[f] = 9 - 5.7 * smooth(top - 1.5, top + 0.5, t) if t > top - 1.6 else -1
    save("why1", rods, glow, ceiling)


def why2():
    """Turned up into the ceiling: the tallest rod touches, and everything goes down with it."""
    field, tall, _ = loop()
    rods, glow = empty(length("why2", 0.6))
    bed = np.zeros(len(rods))
    top = field.max()
    moves, touches = said("why2", "moves"), said("why2", "touches")
    touching = np.clip((field - top * 0.86) / (top * 0.14), 0, 1)
    for f in range(len(rods)):
        t = f / FPS
        gain = 1 + 0.42 * smooth(moves - 0.5, touches + 0.15, t)
        rods[f] = 0.05 + field * gain
        over = max(0, 0.05 + top * gain - CEILING)
        bed[f] = (-over if over > 0 else 0) - 0.10 * np.sin(np.pi * np.clip((t - touches - 0.1) / 0.5, 0, 1))
        flash = max(0, 1 - abs(t - touches - 0.25) / 0.5)
        glow[f] = tint(
            tall * 0.55 + touching * (1.2 + 3.2 * flash) * smooth(touches - 0.4, touches, t),
            ORANGE,
        )
    save("why2", rods, glow, CEILING, bed)


def why3():
    """The four stages in order: spread in time, lift the quiet parts, shave the tips, limit."""
    field, tall, _ = loop()
    rods, glow = empty(length("why3", 0.8))
    bed = np.zeros(len(rods))
    chirp, lifts, shaves, limits = (said("why3", w) for w in ("spread", "lift", "shaves", "limit"))
    late = 1.0 + 3.4 * np.exp(-(((np.arange(BANDS) - 8.5) / 4.2) ** 2)) + 1.4 * (np.arange(BANDS) < 8)

    def spread(amount):
        rows = np.arange(ROWS)
        moved = np.stack([np.interp(rows - late[k] * amount, rows, field[:, k]) for k in range(BANDS)], 1)
        side = 0.55 * amount
        return (moved + side * np.roll(moved, 1, 0) * 0.55 + side * np.roll(moved, -1, 0) * 0.55) / (1 + side * 0.75)

    for f in range(len(rods)):
        t = f / FPS
        wide = smooth(chirp - 0.1, chirp + 1.6, t)
        first = spread(wide)
        up = smooth(lifts - 0.1, lifts + 1.3, t)
        lift = np.clip(1 - first / 1.5, 0, 1) * up * 0.62 * np.clip(first / 0.18, 0, 1)
        over = np.clip(first + lift - 2.02, 0, None)
        cut = first + lift - over * smooth(shaves - 0.1, shaves + 0.55, t)
        last = cut * (1 + 0.5 * smooth(limits - 0.25, limits + 1.3, t))
        rods[f] = 0.05 + last
        tips = 3.0 * smooth(shaves - 0.5, shaves, t) * (1 - 0.85 * smooth(shaves + 0.45, shaves + 1.3, t))
        glow[f] = (
            tint(np.clip((first - 1.3) / 0.9, 0, 1) * 0.9 * wide * (1 - up), TEAL)
            + tint(np.clip(lift / 0.5, 0, 1) * 0.6 * (1 - smooth(shaves - 0.2, shaves + 0.4, t)), GREEN)
            + tint(np.clip(over / 0.35, 0, 1) * tips, ORANGE)
            + tint(np.clip((last - 2.6) / 0.45, 0, 1) * 0.9 * smooth(limits + 0.4, limits + 1.4, t), ORANGE)
            + tint(tall * 0.35 * (1 - wide), ORANGE)
        )
        bed[f] = -0.07 * max(0, 1 - abs(t - limits - 1.45) / 0.25)
    save("why3", rods, glow, CEILING, bed)


def chirp():
    """One synth snap: 24 bands, and a strip for their sum. Each band's delay is measured from the plug-in's render."""
    at = 9 * BAR + 2 * 8400 - 240
    dry, wet = (read(name)[at : at + 7800, 0] for name in ("stems/t-snap.wav", "probe/take-snap.wav"))
    size = 1 << 15
    hz = np.fft.rfftfreq(size, 1 / SR)
    before, after = np.fft.rfft(dry, size), np.fft.rfft(wet, size)
    change = after * np.conj(before) / (np.abs(before) ** 2 + 1e-9 * np.abs(before).max() ** 2)
    phase = np.unwrap(np.angle(change))
    delay = -np.gradient(phase, 2 * np.pi * (hz[1] - hz[0])) * 1000
    latency = np.median(delay[(hz > 15000) & (hz < 19000)])
    delay -= latency
    edges = np.linspace(0, 24.2, BANDS + 1)
    scale = np.arange(20, 20000.0)
    centres = np.interp((edges[1:] + edges[:-1]) / 2, bark(scale), scale)
    late = np.array([np.median(delay[(hz > c * 0.93) & (hz < c * 1.07)]) for c in centres])
    print("delay of each band in ms:", np.round(late, 1))

    # the sum's peak as the bands move apart, from the same snap with that phase at 41 strengths
    snap = dry[176 : 176 + 3600]
    one = np.zeros(8192)
    one[1024 : 1024 + len(snap)] = snap * np.linspace(1, 0, len(snap)) ** 0.5
    turn = np.interp(np.fft.rfftfreq(8192, 1 / SR), hz, phase + 2 * np.pi * hz * latency / 1000)
    turn -= turn[0]
    ms, now = 0.3, 8  # one row's length, and the row the snap lands on
    rows = np.arange(ROWS)
    sums = []
    for amount in np.linspace(0, 1, 41):
        y = np.abs(np.fft.irfft(np.fft.rfft(one) * np.exp(1j * turn * amount)))
        sums.append(
            [y[int(1088 + (i - now - 0.5) * ms * 48) : int(1088 + (i - now + 0.5) * ms * 48) + 1].max() for i in rows]
        )
    total = np.array(sums) / np.max(sums)

    rods, glow = empty(length("chirp2", 0.8), BANDS + 4)
    stack, moves, later, sweeps, levels = (
        said("chirp2", w) for w in ("stack", "chirp", "later", "frequencies", "levels")
    )
    column = np.arange(BANDS)
    for f in range(len(rods)):
        t = f / FPS
        amount = smooth(moves + 0.2, later + 0.2, t)
        ridge = np.exp(-(((rows[:, None] - now - (late * amount / ms)[None]) / 1.15) ** 2))
        ridge = ridge * smooth(0, 1, (t - 0.5) * 0.75 - column / 60)[None]
        rods[f, :, :BANDS] = 0.05 + 1.55 * ridge
        sweep = np.exp(-(((column - (t - sweeps + 0.15) * 26) / 2.2) ** 2)) * (sweeps - 0.3 < t < sweeps + 1.3)
        level = max(0, 1 - abs(t - levels - 0.35) / 0.55)
        glow[f, :, :BANDS] = tint(ridge * (0.35 + 0.75 * amount + 1.6 * sweep[None] + level), TEAL)
        k = min(39, int(amount * 40))
        strip = total[k] * (1 - (amount * 40 - k)) + total[k + 1] * (amount * 40 - k)
        show = smooth(stack - 0.2, stack + 1.5, t)
        rods[f, :, BANDS + 2 :] = 0.05 + (3.15 * strip * show)[:, None]
        hot = np.clip((3.15 * strip - 1.2) / 1.6, 0, 1)
        light = tint(np.clip(strip * 3, 0, 1) * show, WHITE * 0.5) + tint(hot * show * 1.9, ORANGE)
        glow[f, :, BANDS + 2 :] = light[:, None]
    save("chirp", rods, glow, delay=late)


def opening():
    drums = read("stems/t-drums.wav")
    running("open", drums, 7, loudest(drums[: 4 * BAR]))


def title():
    running("title", read("probe/take-push.wav")[8 * BAR :], 9, loudest(read("stems/t-drums.wav")[: 4 * BAR]) * 2.2)


def outro():
    full = read("probe/take-master.wav")[8 * BAR :]
    running("outro", full, 10, loudest(full))


SHOTS = {"open": opening, "title": title, "why1": why1, "why2": why2, "why3": why3, "chirp": chirp, "outro": outro}

if __name__ == "__main__":
    for shot in sys.argv[1:] or SHOTS:
        SHOTS[shot]()
