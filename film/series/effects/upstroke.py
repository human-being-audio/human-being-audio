# SPDX-License-Identifier: AGPL-3.0-or-later
"""Dry short rhythm guitar, generated entirely from strings, contact and amp models."""
import numpy as np
from scipy import signal

RATE = 48_000
FS = RATE * 2
T = np.arange(round(.24 * FS)) / FS
# Order follows the pick, from the top string toward the bass.
OPEN = (64, 59, 55, 50)
CHORDS = {"dm": (5, 6, 7, 7), "c": (3, 5, 5, 5)}
# Speed (ms/string), pressure release (ms), pick distance from bridge (mm), touch.
TAKES = ((6.8, 83, 61, 1.02), (8.2, 75, 72, .91), (7.3, 96, 68, 1.07), (6.6, 79, 54, .95))


def band(x, edge, kind, order=2):
    return signal.sosfilt(signal.butter(order, edge, btype=kind, fs=FS, output="sos"), x)


def bump(x, hz, q, db):
    b, a = signal.iirpeak(hz, q, fs=FS)
    return x + (10**(db / 20) - 1) * signal.lfilter(b, a, x)


def contact(t, rng, low, high, duration):
    noise = band(rng.standard_normal(t.size), (low, high), "bandpass")
    # Skimming the edge of the pick before it slips off the string.
    return noise / np.std(noise) * np.exp(-abs(t) / duration) * np.minimum(1, T / .001)


def string(index, fret, start, lift, pick_mm, rng):
    t = np.maximum(0, T - start)
    after = np.maximum(0, T - lift)
    length = 648 * 2 ** (-fret / 12)
    finger = (2.0, -.8, 1.7, -2.3)[index] + rng.normal(0, 1.4)
    f0 = 440 * 2 ** ((OPEN[index] + fret + .01 * finger - 69) / 12)
    stiff = (.000025, .000068, .00019, .000083)[index]
    # Triangular pluck differentiated by a magnetic pickup at a fixed body position.
    pick = (pick_mm + index * 2.5 + rng.normal(0, 2.2)) / length
    bend = rng.uniform(.008, .015) * .012
    cycles = t + bend * (1 - np.exp(-t / .012)) - .29 * after**2
    out = np.zeros_like(t)
    for n in range(1, int(11800 / f0)):
        f = f0 * n * np.sqrt(1 + stiff * (n*n - 1))
        harmonic = np.pi * n
        pluck = np.sin(harmonic * pick) / (harmonic * pick * (1 - pick))
        pickup = .72 * np.sin(harmonic * 102 / length) + .28 * np.sin(harmonic * 154 / length)
        loss = (7.9 + .0014 * f + 9e-7 * f**2) * t
        loss += (103 + .008 * f) * after**2 / (after + .004)
        phase = 2 * np.pi * f * cycles
        out += pluck * pickup * np.sin(phase) * np.exp(-loss)
    scratch = contact(T - start + .0004, rng, 1150, 7200, .0028)
    lift_noise = contact(T - lift - .006, rng, 380, 4300, .003)
    return out + .49 * scratch + .105 * lift_noise


def stroke(frets, take, rng):
    spacing, lift, pick, velocity = take
    x = np.zeros_like(T)
    start = .0034
    for i, fret in enumerate(frets):
        amp = velocity * (1.0, 1.05, .95, .7)[i] * rng.uniform(.9, 1.1)
        mute = (lift + rng.normal(0, 3.4)) / 1000
        x += amp * string(i, fret, start, mute, pick, rng)
        start += spacing * rng.uniform(.82, 1.18) / 1000
    # A clean combo, a little compression and a small speaker in a dry cabinet.
    x = band(x, 215, "highpass")
    x = bump(x, 3120, 1.3, 3.4)
    x = np.tanh(.35 * x + .08) - np.tanh(.08)
    x = bump(x, 390, 1.15, -1.2)
    x = bump(x, 830, 1.05, -1.0)
    x = bump(x, 1800, 1.4, 2.2)
    x = band(x, 4900, "lowpass", 4)
    x = band(x, 100, "highpass")
    x *= np.clip((.23 - T) / .024, 0, 1)
    x *= np.clip((T - .00075) / .002, 0, 1)
    return signal.resample_poly(x, 1, 2)


def guitar():
    strokes = {}
    for key, frets in CHORDS.items():
        for j, take in enumerate(TAKES, 1):
            rng = np.random.default_rng(230 * frets[0] + j)
            strokes[f"{key}{j}"] = stroke(frets, take, rng)
    gain = 10**(-3 / 20) / max(np.max(abs(x)) for x in strokes.values())
    return {name: np.column_stack((x, x)) * gain for name, x in strokes.items()}
