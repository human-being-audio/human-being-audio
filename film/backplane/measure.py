"""The numbers on screen, measured from what Live played. Writes `measured.json` in the work folder."""

import json
from itertools import pairwise

import numpy as np
import soundfile as sf
from scipy import signal

from racks import BAR, BEAT, METER, RATE, STEMS, TUNE, WORK, bench, db

TAKES = WORK / "takes"
SPAN = BAR * BEAT


def take(name):
    """Live's sound from bar 1: every take starts with its loop's first kick or note."""
    a, rate = sf.read(TAKES / f"{name}.wav")
    assert rate == RATE
    return a[int(np.argmax(abs(a).max(1) > 1e-4)) :]


def rms(a):
    return db(np.sqrt((a**2).mean()))


def bars(a, first, last):
    return a[first * SPAN : last * SPAN]


def onsets():
    """Where the loop's hits are, in samples from its start: the strongest rises in level."""
    loop = np.abs(sf.read(STEMS / "loop.wav")[0]).max(1)
    level = signal.lfilter(np.ones(96) / 96, 1, loop)
    rise = np.maximum(0, level[480:] - level[:-480])
    floor, at, out = np.sort(rise)[int(0.985 * len(rise))], 0, []
    while at < len(rise):
        if rise[at] > floor:
            out.append(at + 300)
            at += int(0.15 * RATE)
        else:
            at += 1
    return out


def hit(a, at):
    return np.median([db(abs(a[h - 240 : h + 720]).max()) for h in at if h + 7000 < len(a)])


def after(a, at):
    return np.median([rms(a[h + 1920 : h + 6000]) for h in at if h + 7000 < len(a)])


def band(a, low, high):
    return signal.sosfiltfilt(signal.butter(4, [low, high], "bandpass", fs=RATE, output="sos"), a, axis=0)


def drums():
    a, at = take("drums"), onsets()
    out = {}
    for name, first in (("dry", 0), ("all", 4), ("kept", 12)):
        # The first bar after a change still holds what the split had buffered.
        part = bars(a, first, first + 4)
        here = [h - SPAN * (first % 8) for h in at]
        here = [h for h in here if h > 4800]
        out[name] = dict(punch=hit(part, here) - after(part, here), loudness=METER.integrated_loudness(part))
        out[name]["shape"] = [float(abs(part[i : i + 480]).max()) for i in range(0, SPAN * 2, 480)]
    return out


def loop():
    a, at = take("loop"), onsets()
    dry = bars(a, 0, 4)
    here = [h for h in at if 4800 < h < 4 * SPAN]
    out = {}
    for name, first, last in (("air down", 26, 32), ("hits up", 36, 38), ("hits down", 40, 44)):
        part = bars(a, first, last)
        mine = [h - SPAN * (first % 8) for h in at]
        mine = [h for h in mine if h > 4800]
        whole = bars(np.tile(sf.read(STEMS / "loop.wav")[0], (2, 1)), first % 8, first % 8 + last - first)
        level = hit(dry, here) - hit(bars(sf.read(STEMS / "loop.wav")[0], 0, 4), here)
        out[name] = dict(
            hits=hit(part, mine) - hit(whole, mine) - level,
            between=after(part, mine) - after(whole, mine) - level,
            cymbals=after(band(part, 4000, 14000), mine) - after(band(whole, 4000, 14000), mine) - level,
        )
    return out


def bass():
    a = take("bass")
    low = band(a.mean(1), 28, 75)
    step = int(0.35 * RATE)
    out = {}
    for name, first, last in (("dry", 0, 4), ("all", 4, 12), ("kept", 12, 20)):
        part = bars(low, first, last)[step : -step // 2]
        levels = [rms(part[i : i + step]) for i in range(0, len(part) - step, step)]
        out[name] = dict(swing=float(np.ptp(levels)), mean=float(np.mean(levels)), levels=[float(v) for v in levels])
    return out


def added_up():
    """With nothing loaded, how far the engine's output strays from its input anywhere from 30 Hz to 16 kHz, in dB."""
    dry = sf.read(STEMS / "loop.wav")[0]
    out, _ = bench(dry, {})
    f, cross = signal.csd(dry[:, 0], out[:, 0], fs=RATE, nperseg=4096)
    _, power = signal.welch(dry[:, 0], fs=RATE, nperseg=4096)
    return dict(strays=float(abs(db(abs(cross / power))[(f > 30) & (f < 16000)]).max()))


def deep():
    """The bass before and after its curve was bent: a spectrum to draw, the sub, and what a phone could play."""
    a, out = take("deep").mean(1), {}
    for name, first, last in (("dry", 0, 4), ("bent", 12, 28)):
        part = bars(a, first, last)
        f, power = signal.welch(part, fs=RATE, nperseg=16384)
        edges = np.geomspace(25, 8000, 97)
        level = [
            db(np.sqrt(np.interp(np.geomspace(lo, hi, 9), f, power).mean() * (hi - lo))) for lo, hi in pairwise(edges)
        ]
        level = signal.savgol_filter(np.maximum(level, -95), 13, 2)  # the shape, not every partial of every note
        out[name] = dict(sub=rms(band(part, 28, 120)), phone=rms(band(part, 300, 8000)), spectrum=level.tolist())
    return out


def song():
    """How far each of the tune's notes lies from the note Live sent, in cents, while the drums play alone."""
    a, out = take("song-live").mean(1), []
    for n, key in enumerate(TUNE):
        part = a[4 * SPAN + 2 * n * BEAT : 4 * SPAN + (2 * n + 2) * BEAT]
        power, f = abs(np.fft.rfft(part * np.hanning(len(part)), 1 << 19)), np.fft.rfftfreq(1 << 19, 1 / RATE)
        wanted = 440 * 2 ** ((key - 69) / 12)
        near = (f > wanted * 0.944) & (f < wanted * 1.059)
        out.append(float(1200 * np.log2(f[near][power[near].argmax()] / wanted)))
    return dict(notes=dict(furthest=max(map(abs, out)), cents=out))


if __name__ == "__main__":
    found = {}
    for name, measure in dict(drums=drums, loop=loop, bass=bass, deep=deep, song=song).items():
        if (TAKES / f"{name}.wav").exists():
            found[name] = measure()
            brief = {
                k: {q: round(float(w), 1) for q, w in v.items() if not isinstance(w, list)}
                for k, v in found[name].items()
            }
            print(name, json.dumps(brief))
    found["loop"] |= {"nothing loaded": added_up()}
    print("nothing loaded:", found["loop"]["nothing loaded"])
    (WORK / "measured.json").write_text(json.dumps(found, default=float))
