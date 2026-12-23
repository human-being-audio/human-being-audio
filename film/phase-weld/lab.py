"""The studio's synths and Phase Weld's own engine, offline: parts, takes and what they measure."""

import hashlib
import json
import subprocess
from pathlib import Path

import numpy as np
from scipy import signal

FILM = Path(__file__).resolve().parents[1]
BUILD = FILM / "build/phase-weld"
PRODUCTS = FILM.parent / "products"
RATE = 48000
HOSTS = {120: (BUILD / "print120", 24000), 171.428571: (FILM / "build/instruments/print-instrument", 16800)}


def play(product, patch, notes, beats, lanes=None, bpm=120, edit=None):
    """One factory patch played by its own engine. Lanes are normalised: a number or (beat, value) points."""
    host, beat = HOSTS[bpm]
    preset = json.loads((PRODUCTS / product / "presets" / f"{patch}.json").read_text()) | (edit or {})
    events = []
    for at, length, key, velocity in notes:
        events += [(round(at * beat), key, velocity), (round((at + length) * beat), key, 0)]
    lanes = {k: [(0, v)] if np.isscalar(v) else v for k, v in (lanes or {}).items()}
    job = dict(
        product=product,
        preset=preset,
        events=sorted(events, key=lambda e: (e[0], e[2])),
        frames=round(beats * beat),
        lanes=lanes,
    )
    data = (json.dumps(job) + "\n").encode()
    cache = BUILD / "audio" / f"{product}-{hashlib.sha256(host.read_bytes() + data).hexdigest()[:24]}.npy"
    if not cache.exists():
        raw = subprocess.run([host], input=data, capture_output=True, check=False)
        if raw.returncode:
            raise RuntimeError(raw.stderr.decode())
        cache.parent.mkdir(parents=True, exist_ok=True)
        np.save(cache, np.frombuffer(raw.stdout, "f4").reshape(-1, 2))
    return np.load(cache).astype(float)


def weld(track, key, preset, edit=None, lanes=None, bpm=120):
    """Phase Weld on a track, keyed by another. Lanes hold real units: {name: [(second, value)]}."""
    patch = json.loads((PRODUCTS / "phase-weld/presets" / f"{preset}.json").read_text()) | (edit or {})
    job = dict(preset=patch, frames=len(track), lanes=lanes or {}, bpm=bpm)
    data = (json.dumps(job) + "\n").encode() + track.astype("f4").tobytes() + key.astype("f4").tobytes()
    raw = subprocess.run([FILM / "build/learn/audio/bin/weld-bench"], input=data, capture_output=True, check=False)
    if raw.returncode:
        raise RuntimeError(raw.stderr.decode())
    split = track.size * 4
    audio = np.frombuffer(raw.stdout[:split], "f4").reshape(-1, 2).astype(float)
    rows = np.frombuffer(raw.stdout[split:], "f4").reshape(-1, 102)
    return audio, dict(
        t=rows[:, 0],
        raw=rows[:, 1],
        locked=rows[:, 2],
        coherence=rows[:, 3],
        collision=rows[:, 4],
        gain=rows[:, 6:30],
        part=rows[:, 30:54],
        main=rows[:, 54:78],
        key=rows[:, 78:102],
    )


def band(a, low, high):
    return signal.sosfiltfilt(signal.butter(4, [low, high], "bandpass", fs=RATE, output="sos"), a, axis=0)


def db(x):
    return 20 * np.log10(np.maximum(x, 1e-9))


def peak(a, level):
    return a * 10 ** (level / 20) / abs(a).max()


def hits(mix, beats, beat, seconds=0.12, low=30, high=110):
    """RMS level of the low end in the first moments of each hit, in dB."""
    b = band(mix, low, high)
    return np.array([db(np.sqrt((b[round(t * beat) : round(t * beat + seconds * RATE)] ** 2).mean())) for t in beats])
