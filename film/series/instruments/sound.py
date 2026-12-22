# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Render the 12 score sessions. One bar is exactly 42 film frames."""

import hashlib
import json
import subprocess
from pathlib import Path

import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy import ndimage, signal

HERE = Path(__file__).resolve().parent
FILM = HERE.parents[1]
BUILD = FILM / "build/instruments"
HOST = BUILD / "print-instrument"
CHAPTERS = json.loads((HERE / "chapters.json").read_text())
BAR, BEAT, RATE = 67200, 16800, 48000
METER = pyln.Meter(RATE)


def play(product, patch, notes=(), lanes=None, bars=8, source=None):
    if isinstance(patch, int):
        patch = CHAPTERS[product][patch]["source"]
    preset = json.loads((FILM.parent / "products" / product / "presets" / f"{patch}.json").read_text())
    if product == "subprint" and preset.get("autoPrint"):
        preset["printStacks"] = 1
    events = []
    for at, length, key, level in notes:
        events.extend([(round(at * BEAT), int(key), float(level)), (round((at + length) * BEAT), int(key), 0)])
    automation = {}
    for key, curve in (lanes or {}).items():
        if np.isscalar(curve):
            curve = [(0, curve)]
        elif np.isscalar(curve[0]):
            curve = list(zip(np.linspace(0, bars * 4, len(curve)), curve, strict=True))
        assert all(0 <= v <= 1 for _, v in curve), (key, curve)
        automation[key] = curve
    job = {
        "product": product,
        "preset": preset,
        "events": sorted(events),
        "frames": round(BAR * bars),
        "lanes": automation,
    }
    data = (json.dumps(job) + "\n").encode()
    if source is not None:
        assert source.shape == (job["frames"], 2)
        data += source.astype("f4").tobytes()
    # Include both the engine build and complete performance in the cache key.
    digest = hashlib.sha256(HOST.read_bytes() + data).hexdigest()
    cache = BUILD / f"{product}-{digest}.npy"
    if cache.exists():
        return np.load(cache).astype(float)
    raw = subprocess.check_output([HOST], input=data)
    a = np.frombuffer(raw, "f4").reshape(job["frames"], 2)
    if not np.isfinite(a).all() or abs(a).max() < 1e-5:
        raise ValueError(f"Bad render {patch}")
    np.save(cache, a)
    return a.astype(float)


def zero(bars=40):
    return np.zeros((round(BAR * bars), 2))


def db(level):
    return 10 ** (level / 20)


def peak(a, level):
    return a * db(level) / np.max(abs(a))


def level(a, target):
    loud = METER.integrated_loudness(a)
    if not np.isfinite(loud):
        raise ValueError("Silent passage")
    return a * db(target - loud)


def filt(a, hz, kind="highpass"):
    return signal.sosfilt(signal.butter(2, hz, btype=kind, fs=RATE, output="sos"), a, axis=0)


def fade(a, end=0.04, start=0.001):
    for clip, duration in [(a, start), (a[::-1], end)]:
        n = min(len(a), round(duration * BEAT))
        clip[:n] *= np.sin(np.linspace(0, np.pi / 2, n))[:, None] ** 2
    return a


def place(bus, beat, a, trim=0, pan=0):
    i = round(beat * BEAT)
    end = min(len(bus), i + len(a))
    bus[i:end] += a[: end - i] * np.sqrt([1 - pan, 1 + pan]) * db(trim)


def echo(a, interval=0.75, amount=-11, repeats=4, cut=750):
    b = a.copy()
    filtered = filt(a, cut)
    for i in range(1, repeats + 1):
        place(b, i * interval, filtered, amount - (i - 1) * 4, 0.65 * (-1) ** i)
    return b


def write(name, mix, dest=FILM / "public/sessions"):
    mix = fade(filt(mix, 23), end=5, start=0.001)
    # Offline linked reduction followed by a soft shoulder. Measure after upsampling to include intersample peaks.
    x = level(mix, -13.55)
    envelope = ndimage.maximum_filter1d(abs(x).max(axis=1), size=960)
    x *= ndimage.uniform_filter1d(np.minimum(1, 0.91 / (envelope + 1e-12)), size=720)[:, None]
    y = abs(x).max(axis=1)
    x *= np.where(y > 0.68, (0.68 + 0.125 * np.tanh((y - 0.68) / 0.125)) / (y + 1e-15), 1)[:, None]
    x = level(x, -14)
    interpolation = signal.resample_poly(x, 4, 1, axis=0)
    if np.max(abs(interpolation)) > db(-0.6):
        # Catch short peaks locally on dynamic, percussion-only sessions.
        maxima = np.max(abs(interpolation).reshape(len(x), -1), axis=1)
        gain_curve = np.minimum(1, db(-1.8) / (ndimage.maximum_filter1d(maxima, size=380) + 1e-12))
        x *= ndimage.uniform_filter1d(gain_curve, size=340)[:, None]
        x = level(x, -14)
        interpolation = signal.resample_poly(x, 4, 1, axis=0)
    gain = min(1, db(-1.68) / np.max(abs(interpolation)))
    x *= gain
    path = dest / name / "music.wav"
    path.parent.mkdir(exist_ok=True, parents=True)
    sf.write(path, x, RATE, "PCM_24")
    print(
        name,
        round(METER.integrated_loudness(x), 2),
        np.round([METER.integrated_loudness(x[b * BAR : (b + 4) * BAR]) for b in range(0, 40, 4)], 1),
        flush=True,
    )
