"""What the narrated walkthroughs share in their mixes: the read cut into lines, music that sits back under them, levels.

A film's own timeline says which line and which stretch of a take plays when; `Mix` holds the voice and the music, and
`finish` sets the loudness and writes the mix and its two stems.
"""

from itertools import pairwise

import numpy as np
import pyloudnorm
import soundfile as sf
from scipy import ndimage, signal

from lab import RATE, db

METER = pyloudnorm.Meter(RATE)


def loudness(a):
    return METER.integrated_loudness(a)


def take(path):
    """Live's sound from bar 1, where the first sound is."""
    a, rate = sf.read(path)
    assert rate == RATE
    return a[int(np.argmax(abs(a).max(1) > 1e-4)) :]


def quiet(read, a, b):
    """The middle of the quietest 60 ms between two times."""
    part = read[round(a * RATE) : round(b * RATE)]
    level = np.convolve(part**2, np.ones(2880) / 2880, "valid")
    return a + (int(level.argmin()) + 1440) / RATE


def spoken(read, a, b):
    """The same stretch without the silence at its ends."""
    part = np.sqrt(np.convolve(read[round(a * RATE) : round(b * RATE)] ** 2, np.ones(960) / 960, "same"))
    on = np.flatnonzero(part > np.percentile(part, 95) * 10 ** (-42 / 20))
    return a + max(0, on[0] / RATE - 0.06), min(b, a + on[-1] / RATE + 0.14)


def halves(cues, read, marks):
    """The cues with the lines in `marks` cut at the words given there, each piece with its own text and word times."""
    out = {}
    for name, cue in cues.items():
        text, words, start = cue["text"], cue["words"], cue["start"]
        for n, mark in enumerate((*marks.get(name, ()), None)):
            here = text.index(mark) if mark else len(text)
            count = len(text[:here].split())
            piece, rest = words[:count], words[count:]
            stop = quiet(read, start + piece[-1][1] + 0.1, start + rest[0][1] + 0.05) if rest else cue["end"]
            first, last = spoken(read, start, stop) if name in marks else (start, stop)
            piece = [[w, a - (first - start), b - (first - start)] for w, a, b in piece]
            out[name + (f".{n}" if n else "")] = dict(text=text[:here].strip(), words=piece, start=first, end=last)
            text, words = text[here:], [[w, a - (stop - start), b - (stop - start)] for w, a, b in rest]
            start = stop
    return out


class Mix:
    """The voice, each line at its place in seconds, and the music laid under it."""

    def __init__(self, read, cues, narration, length):
        assert set(narration) == set(cues), set(narration) ^ set(cues)
        order = sorted(narration, key=lambda name: narration[name])
        assert order == list(cues), "the lines are out of order"
        self.length, self.n = length, round(length * RATE)
        self.voice, self.music, self.speaking = np.zeros((self.n, 2)), np.zeros((self.n, 2)), np.zeros(self.n)
        read = signal.sosfilt(signal.butter(2, 75, "highpass", fs=RATE, output="sos"), read)
        lift = 10 ** ((-18.0 - loudness(read)) / 20)
        ends = {}
        for name, at in narration.items():
            a = read[round(cues[name]["start"] * RATE) : round(cues[name]["end"] * RATE)] * lift
            a[:240] *= np.linspace(0, 1, 240)
            a[-480:] *= np.linspace(1, 0, 480)
            i = round(at * RATE)
            self.voice[i : i + len(a)] += a[:, None]
            ends[name] = at + len(a) / RATE
            self.speaking[max(0, round((at - 0.25) * RATE)) : round((ends[name] + 0.15) * RATE)] = 1
        gaps = [(a, b, narration[b] - ends[a]) for a, b in pairwise(order)]
        print("gaps under a quarter second:", [f"{a} to {b} {gap:.2f} s" for a, b, gap in gaps if gap < 0.25])
        # a plosive or two stand 8 dB over the read: hold the voice's own peaks, so nothing else has to give way
        top = 10 ** (-5.0 / 20) / np.maximum(np.abs(self.voice[:, 0]), 1e-9)
        self.voice *= ndimage.uniform_filter1d(ndimage.minimum_filter1d(np.minimum(1, top), 480), 480)[:, None]
        # half-second moves, so the music settles under a line instead of pumping on it
        near = ndimage.maximum_filter1d(self.speaking, round(0.7 * RATE))
        self.under = ndimage.uniform_filter1d(near, round(0.55 * RATE))

    def lay(self, a, at, length, begin=0.0, duck=8.0, fade=(0.006, 0.006), gain=0.0, through=None):
        """A stretch of `a` on the timeline, all in seconds. `duck` is how far it sits back under the voice, in dB."""
        a = a[round(begin * RATE) : round((begin + length) * RATE)] * 10 ** (gain / 20)
        a = through(a) if through else a
        i = round(at * RATE)
        a = a[: self.n - i]
        ride = 10 ** (-duck * self.under[i : i + len(a)] / 20)
        for edge, seconds in enumerate(fade):
            k = min(len(a), max(1, round(seconds * RATE)))
            curve = np.sin(np.linspace(0, np.pi / 2, k)) ** 2
            if edge:
                ride[-k:] *= curve[::-1]
            else:
                ride[:k] *= curve
        self.music[i : i + len(a)] += a * ride[:, None]

    def finish(self, out, work):
        """-15.5 LUFS and never over -1.4 dBTP: `mix.wav` in `out`, the music and the voice alone in `work`."""
        mix = self.voice + self.music
        mix *= 10 ** ((-15.5 - loudness(mix)) / 20)
        over = np.abs(signal.resample_poly(mix, 4, 1, axis=0)).max(1).reshape(-1, 4).max(1)
        need = np.minimum(1, 10 ** (-1.4 / 20) / np.maximum(over, 1e-9))
        hold = ndimage.uniform_filter1d(ndimage.minimum_filter1d(need, 480), 480)
        mix *= hold[:, None]
        out.mkdir(parents=True, exist_ok=True)
        sf.write(out / "mix.wav", mix, RATE, "PCM_24")
        sf.write(work / "music-stem.wav", self.music, RATE, "PCM_24")
        sf.write(work / "voice-stem.wav", self.voice, RATE, "PCM_24")
        second = hold[: int(self.length) * RATE].reshape(-1, RATE).min(1)
        print("limiter over 1.4 dB:", [f"{t}:{db(g):.1f}" for t, g in enumerate(second) if g < 0.85])
        peak = db(np.abs(signal.resample_poly(mix, 4, 1, axis=0)).max())
        print(
            f"mix {loudness(mix):.1f} LUFS, {peak:.1f} dBTP, {self.length} s, speech {self.speaking.mean():.0%}, "
            f"longest quiet stretch {self.rest():.1f} s"
        )

    def rest(self):
        edges = np.flatnonzero(np.diff(np.concatenate([[1], self.speaking, [1]])))
        return max(edges[1::2] - edges[::2]) / RATE
