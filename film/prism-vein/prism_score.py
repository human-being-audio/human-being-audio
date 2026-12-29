"""One audio cut, with two sets of levels for the narrated and uninterrupted versions."""

import json
from pathlib import Path

import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy import ndimage, signal

from framing import SOURCE

HERE = Path(__file__).parent
# Destination, source and length in four-bar phrases at 150 BPM.
SECTIONS = [
    (0, 11, 2),
    (2, 0, 1),
    (3, 3, 2),
    (5, 0, 2),
    (7, 0, 2),
    (9, 0, 2),
    (11, 0, 2),
    (13, 3, 2),
    (15, 3, 2),
    (17, 1, 4),
    (21, 4, 5),
    (26, 9, 2),
    (28, 3, 1),
    (29, 3, 1),
    (30, 3, 1),
    (31, 10, 1),
    (32, 10, 1),
    (33, 14, 2),
    (35, 14, 1),
    (36, 0, 2),
    (38, 0, 2),
    (40, 10, 1),
    (41, 10, 1),
    (42, 11, 2),
    (44, 11, 2),
    (46, 11, 2),
    (48, 16, 4),
    (52, 20, 1),
    (53, 21, 3),
    (56, 24, 4),
    (60, 27, 2),
    (62, 29, 4),
    (66, 33, 5),
    (71, 0, 1),
    (72, 40, 3),
]
rate = 48000
N = rate * 480
lap = 6.4


def samples(t):
    return round(t * rate)


def gain(db):
    return 10 ** (db / 20)


def level(x):
    return pyln.Meter(rate).integrated_loudness(x)


def edge(x, secs, tail):
    a = min(len(x), samples(secs))
    b = min(len(x), samples(tail))
    x[:a].T[:] *= np.linspace(0, 1, a)
    x[-b:].T[:] *= np.linspace(1, 0, b)
    return x


def limit(x, db):
    g = np.minimum(1, gain(db) / np.maximum(np.abs(x).max(axis=1), 1e-7))
    x *= ndimage.uniform_filter1d(ndimage.minimum_filter1d(g, 960), 800)[:, None]
    return x


def capture():
    x, sr = sf.read(SOURCE / "captures/master.wav", dtype="float32")
    assert sr == rate and x.shape[1] == 2
    start = int(np.argmax(abs(x).max(axis=1) > 1e-4))
    log = dict(
        r.split()[:2] for r in (SOURCE / "captures/master.log").read_text().splitlines() if r.startswith("FIRST_")
    )
    v0 = start / rate + float(log["FIRST_AUDIO_PTS"]) - float(log["FIRST_VIDEO_PTS"])
    return x[start:], v0


def music(x, clean=False):
    y = np.zeros((N, 2), dtype="float32")
    for dest, i, n in SECTIONS:
        a = x[samples(i * lap) : samples((i + n) * lap)].copy()
        assert len(a) == samples(n * lap)
        target = -27 if dest in (5, 7, 9, 11, 13, 15, 36, 38, 40, 41, 46, 60) else -20
        start = samples(dest * lap)
        # The original clean cut rounds to float32 before the fade. The voiced cut rounds after it.
        if clean:
            a *= gain(-16 - level(a))
        else:
            a = a * gain(target - level(a))
        y[start : start + len(a)] = edge(a, 0.001, 1.35 if start + len(a) == N else 0.015)
    return y


def narration():
    voices = []
    cues = []
    for take in ["lily0", "lily1"]:
        audio, sr = sf.read(SOURCE / take / "read.wav", dtype="float32")
        assert sr == rate and audio.ndim == 1
        voices.append(audio)
        cues.append(json.loads((SOURCE / take / "cues.json").read_text()))
    voice = np.zeros((N, 2), dtype="float32")
    last = 0
    for line in (HERE / "narration.txt").read_text().splitlines():
        time, take, index, text = line.split("|", 3)
        start = samples(float(time))
        v = int(take)
        c = cues[v][int(index)]
        assert c["text"] == text, f"Check take {take}, cue {index}"
        a = voices[v][samples(c["start"]) : samples(c["end"])]
        a = signal.sosfilt(signal.butter(2, 74, fs=rate, btype="highpass", output="sos"), a)
        a = edge(a, 0.004, 0.009)
        assert last <= start and start + len(a) <= N
        voice[start : start + len(a)] = (a * gain(-19 - level(a)))[:, None]
        last = start + len(a)
    return limit(voice, -5)


def mix(folder, x):
    clean = limit(music(x, clean=True), -1.65)
    sf.write(folder / "Clean.wav", clean, rate, subtype="PCM_24")
    del clean
    voice = narration()
    bed = music(x)
    # Expose complete passages, keeping a steady bed through adjacent narration.
    speak = (abs(voice[::480, 0]) > 1e-5).astype(float)
    near = ndimage.maximum_filter1d(speak, 220)
    curve = ndimage.uniform_filter1d(near, 105)
    bed *= np.interp(np.arange(N), np.arange(len(curve)) * 480, gain(-8 * curve))[:, None]
    mix = bed + voice
    g = gain(-15.5 - level(mix))
    mix *= g
    limit(mix, -1.55)
    for f, a in [("Narration", voice * g), ("Live", bed * g), ("Mix", mix)]:
        print(f, level(a), 20 * np.log10(np.abs(a).max()))
        sf.write(folder / (f + ".wav"), a, rate, subtype="PCM_24")
