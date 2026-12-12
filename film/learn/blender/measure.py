# SPDX-License-Identifier: AGPL-3.0-or-later
"""Measure the three four-bar examples on the same level and frequency scales."""

import subprocess
import wave

import numpy as np

FRAMES = 168
HOP = 1600
SAMPLE_RATE = 48000
ROOT = 440 * 2 ** ((31 - 69) / 12)
LANES = ("kick", "snare", "hat", "ghost")


def read(path):
    with wave.open(str(path)) as stream:
        if stream.getframerate() != SAMPLE_RATE or stream.getnchannels() != 2:
            raise ValueError(f"Use 48 kHz stereo PCM for {path}")
    data = subprocess.check_output(
        [
            "ffmpeg",
            "-nostdin",
            "-loglevel",
            "error",
            "-i",
            str(path),
            "-f",
            "f32le",
            "-",
        ]
    )
    audio = np.frombuffer(data, "<f4").reshape(-1, 2)
    if audio.shape != (FRAMES * HOP, 2) or not np.isfinite(audio).all():
        raise ValueError(f"Expected 5.6 seconds of finite stereo at 48 kHz in {path}")
    return audio


def harmonics(audio):
    if audio.shape != (FRAMES * HOP, 2):
        raise ValueError("A comparison needs four bars of stereo at 48 kHz")
    # Four-and-a-half cycles give useful pitch resolution while tracking the morph.
    window = np.hanning(4608)[:, None]
    pad = (len(window) - HOP) // 2
    blocks = np.pad(audio, ((pad, pad), (0, 0)))
    bins = np.floor(np.fft.rfftfreq(8192, 1 / SAMPLE_RATE) / ROOT + 0.5).astype(int)
    rows = []
    for i in range(FRAMES):
        frame = blocks[i * HOP : i * HOP + len(window)] * window
        power = np.mean(abs(np.fft.rfft(frame, n=8192, axis=0)) ** 2, axis=1)
        rows.append(np.sqrt(np.bincount(bins, weights=power)[1:49]))
    return np.array(rows) * np.sqrt(2 / (8192 * np.sum(window**2)))


def wave_pair(levels):
    # A fixed phase for each harmonic keeps a free-running oscillator from strobing at 30 fps.
    phase = np.linspace(0, 4 * np.pi, 361)

    # The score sets subSplit to 3.5 times the fundamental.
    def band(first, last):
        multiples = np.arange(first, last + 1)[:, None]
        wave = np.einsum(
            "cfi,ik->cfk", levels[:, :, first - 1 : last], np.sin(multiples * phase)
        )
        scale = np.max(abs(wave))
        if not scale:
            raise ValueError("Both bands must sound in the examples")
        return wave / scale

    return band(1, 3), band(4, 16)


def grid(notes, frame):
    v = np.array([notes[lane] for lane in LANES])
    if v.shape != (4, 64) or not np.logical_and(v >= 0, v <= 127).all():
        raise ValueError("Supply four lanes of 64 MIDI velocities")
    bar = frame // 42
    return v[:, bar * 16 : (bar + 1) * 16] / 127, int((frame % 42 + 0.5) * 16 / 42)


def history(tick, frame, length):
    indices = frame - np.arange(length)
    return np.where(indices < 0, 0, tick[indices.clip(0)])
