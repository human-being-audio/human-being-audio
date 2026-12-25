"""The numbers on screen, measured from what Live played, and the rings in Blender.

`BB Meter` plays every lane alone and then with each change on. Writes `measured.json` and `rings.json` in the work
folder.
"""

import json
from itertools import pairwise

import numpy as np
from scipy import signal

from bones import BAR, BEAT, CHORDS, LANE, LANES, RATE, STEP, WORK, db, groove
from mixdown import take

TAKES = WORK / "takes"
SPAN = BAR * BEAT
LOOP = 4 * SPAN
TURN = 1120  # points round a ring: four bars, five milliseconds each


def rms(a):
    return db(np.sqrt((a**2).mean()))


def band(a, low, high):
    return signal.sosfiltfilt(signal.butter(4, [low, high], "bandpass", fs=RATE, output="sos"), a, axis=0)


def hits(drum):
    """Where the break puts a drum, in samples. The fill's toms leave its last bar out of most comparisons."""
    return [step * STEP for step, name, _, _ in groove() if name == drum and step]


def at(a, where, length=0.09):
    """How loud a lane is on each of those hits."""
    return np.array([rms(a[max(0, h - 120) : h + round(length * RATE)]) for h in where])


def read_at(a, places, taps=64):
    """`a` between its samples, by windowed sinc."""
    out, reach = np.empty((len(places), 2)), np.arange(1 - taps // 2, taps // 2 + 1)
    for i in range(0, len(places), 1 << 16):
        t = places[i : i + (1 << 16)]
        whole = np.floor(t).astype(int)
        x = (t - whole)[:, None] - reach
        window = np.sinc(x) * np.cos(np.pi * x / taps).clip(0) ** 2
        out[i : i + len(t)] = np.einsum("ntc,nt->nc", a[(whole[:, None] + reach).clip(0, len(a) - 1)], window)
    return out


def straightened(a, kick, again):
    """The take without the drift between Live's sound card and the recorder's clock, a few parts in a million.

    The kick's lane plays at bar `kick` and at bar `again` with only the snare changed: the right drift is the one that
    makes them cancel.
    """
    spot = np.arange(SPAN // 2) + SPAN // 4

    def left(drift):
        one, two = (read_at(a, (bar * SPAN + spot) * (1 + drift)) for bar in (kick, again))
        return rms(two - one) - rms(one)

    drift, step = 0.0, 4e-6
    while step > 2e-9:
        drift = min((drift + n * step for n in range(-5, 6)), key=left)
        step /= 4
    print(f"recorder drift {drift * 1e6:.2f} parts per million, kick cancels to {left(drift):.0f} dB")
    return read_at(a, np.arange(int(len(a) / (1 + drift)) - 64) * (1 + drift))


def notes(a):
    """How much of a snare's ring, 150 Hz to 1 kHz and 30 to 300 ms after it is hit, lands near each note, C to B."""
    f = np.fft.rfftfreq(1 << 17, 1 / RATE)
    pitch = 69 + 12 * np.log2(np.maximum(f, 1) / 440)
    total = np.zeros(12)
    for h in hits("snare"):
        if h + 14400 < len(a):
            x = a[h + 1440 : h + 14400].mean(1)
            power = abs(np.fft.rfft(x * np.hanning(len(x)), 1 << 17)) ** 2 * ((f > 150) & (f < 1000))
            total += [power[np.round(pitch) % 12 == note].sum() / power.sum() for note in range(12)]
    return total / total.sum()


def spectrum(a, points=120, low=25, high=2000):
    f, power = signal.welch(a.mean(1), fs=RATE, nperseg=16384)
    edges = np.geomspace(low, high, points + 1)
    level = [db(np.sqrt(np.interp(np.geomspace(lo, hi, 9), f, power).mean() * (hi - lo))) for lo, hi in pairwise(edges)]
    return signal.savgol_filter(level, 9, 2).tolist()


def level(a):
    """Four bars of loudness, 0 to 1 over the top 45 dB, one value per point round the ring."""
    power = np.convolve((np.concatenate([a, a]) ** 2).mean(1), np.ones(480) / 480, "same")[LOOP // 2 : LOOP // 2 + LOOP]
    power = np.roll(power, LOOP // 2)[:: LOOP // TURN]
    return 10 * np.log10(power + 1e-12)


def main():
    whole = straightened(take(TAKES / "meter.wav"), 0, 44)

    def part(bar):
        return whole[bar * SPAN : bar * SPAN + LOOP]

    def less(a, b):
        """How far below `b` their difference lies, in dB, away from the bars where the lane changes."""
        return rms(a[4800:-4800] - b[4800:-4800]) - rms(b[4800:-4800])

    lanes = [part(4 * n) for n in range(8)]
    kick, snare, ghost = (lanes[LANE[name]] for name in ("kick", "snare", "ghost"))
    full, tuned = part(52), part(40)
    alone = [h for h in hits("ghost") if h < 3 * SPAN]
    before, after = notes(snare), notes(tuned)
    held = [sorted({key % 12 for key in chord}) for chord in CHORDS]
    kicks = take(TAKES / "kicks.wav")
    dry, new = kicks[4 * SPAN : 8 * SPAN], kicks[12 * SPAN : 16 * SPAN]
    found = dict(
        together=dict(strays=less(sum(lanes), full)),
        ghosts=dict(
            ghosts=float(np.median(at(part(32), alone) - at(ghost, alone))),
            snare=float(np.median(at(part(36), hits("snare")) - at(snare, hits("snare")))),
        ),
        tune=dict(
            before=before.tolist(),
            after=after.tolist(),
            chords=held,
            fitsBefore=float(np.mean([before[chord].sum() for chord in held])),
            fitsAfter=float(np.mean([after[chord].sum() for chord in held])),
            kick=less(part(44), kick),
        ),
        kick=dict(
            dry=rms(band(dry, 25, 60)), new=rms(band(new, 25, 60)), curves=dict(dry=spectrum(dry), new=spectrum(new))
        ),
        lanes={name: rms(a) for name, a in zip(LANES, lanes, strict=True)},
    )
    for name, row in found.items():
        print(name, {k: round(float(v), 2) for k, v in row.items() if isinstance(v, (int, float))})
    print("the snare rings loudest on note", int(before.argmax()), "then", int(after.argmax()), "of 0 to 11 from C")
    (WORK / "measured.json").write_text(json.dumps(found, default=float))
    rows = [level(a) for a in (*lanes, full)]
    top = max(float(row.max()) for row in rows)
    rows = [np.round(np.clip((row - top) / 45 + 1, 0, 1), 4).tolist() for row in rows]
    (WORK / "rings.json").write_text(json.dumps(dict(lanes=rows[:8], whole=rows[8])))


if __name__ == "__main__":
    main()
