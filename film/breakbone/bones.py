"""The Breakbone walkthrough's break and its music: 171.43 BPM, so a bar is 1.4 s and 42 film frames.

The break is sequenced here from single CC0 hits, cut from the reference stems of the research page's held-out kits. They
go through one room and a touch of tape, so it reaches Breakbone as one stereo recording and we know every right answer.
"""

import sys
from pathlib import Path

import numpy as np
import pyloudnorm
import soundfile as sf
from scipy import signal

FILM = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(FILM / "phase-weld"))

from lab import RATE, db, play  # noqa: E402

WORK = Path.home() / ".cache/hba-media/work/breakbone"
STEMS = FILM / "build/breakbone/stems"
KITS = FILM.parent / "web/public/research/breakbone/audio"
METER = pyloudnorm.Meter(RATE)
BPM, BEAT, BAR = 171.428571, 16800, 4
STEP = BEAT // 4
LANES = ("Kick", "Main Snare", "Ghost Snare", "Hats", "Ride / Crash", "Toms", "Clap / Perc", "Room")
# Where each hit is cut from: (kit, stem, second, length).
HITS = {
    "kick": [("r6-studio", "kick", *at) for at in ((1.28, 0.55), (2.30, 0.6), (0.25, 0.42))],
    "snare": [("r6-studio", "main-snare", *at) for at in ((1.54, 0.9), (2.56, 0.9))],
    "ghost": [("r6-studio", "ghost-snare", *at) for at in ((1.18, 0.22), (1.79, 0.14), (2.97, 0.24), (0.98, 0.18))],
    "hat": [("r5-longform", "hats", at, 0.11) for at in (0.10, 0.57, 1.30, 1.54, 2.27)],
    "tom": [("r6-studio", "toms", *at) for at in ((3.07, 0.39), (0.41, 0.9), (3.74, 0.24))],
}
LANE = dict(kick=0, snare=1, ghost=2, hat=3, tom=5)
LEVEL = dict(kick=0.62, snare=0.95, ghost=0.62, hat=0.42, tom=0.75)
KICKS = ((0, 2, 10), (0, 2, 7, 10), (0, 2, 10, 11), (0, 2, 9))
SNARES = ((4, 12), (4, 12), (4, 12), (4,))
GHOSTS = (
    ((7, 0.7), (9, 0.55), (15, 0.6)),
    ((6, 0.5), (9, 0.75), (14, 0.5), (15, 0.75)),
    ((7, 0.75), (9, 0.6), (14, 0.55)),
    ((6, 0.6), (7, 0.8)),
)
FILL = ((10, 0, 0.9), (12, 0, 1.0), (13, 1, 0.85), (14, 1, 0.95), (15, 2, 1.0))


def loud(a, lufs):
    return a * 10 ** ((lufs - METER.integrated_loudness(a)) / 20)


def cut(kit, stem, at, length):
    a, rate = sf.read(KITS / kit / f"ref-{stem}.flac")
    assert rate == RATE
    start = round((at - 0.004) * RATE)
    a = np.array(a[start : start + round(length * RATE)], dtype=float)
    tail = round(0.03 * RATE)
    a[-tail:] *= np.cos(np.linspace(0, np.pi / 2, tail))[:, None] ** 2
    a[:96] *= np.linspace(0, 1, 96)[:, None]
    return a


def groove():
    """(step, drum, velocity, which hit) over four bars of sixteen steps."""
    for bar in range(4):
        for step in range(0, 16, 2):
            yield bar * 16 + step, "hat", 0.9 if step % 4 == 0 else 0.62, (bar * 8 + step // 2) % 5
        for step in KICKS[bar]:
            yield bar * 16 + step, "kick", 1.0 if step in (0, 10) else 0.8, (bar + step) % 3
        for step in SNARES[bar]:
            yield bar * 16 + step, "snare", 1.0, (bar + step // 8) % 2
        for step, velocity in GHOSTS[bar]:
            yield bar * 16 + step, "ghost", velocity, (bar * 3 + step) % 4
    for step, which, velocity in FILL:
        yield 48 + step, "tom", velocity, which


def fused():
    """The break as one recording, and what each drum put into it."""
    kit = {drum: [cut(*hit) for hit in hits] for drum, hits in HITS.items()}
    n = 64 * STEP
    lanes = np.zeros((8, n + RATE, 2))
    human = np.random.default_rng(5)
    for step, drum, velocity, which in groove():
        at = step * STEP + (int(human.integers(-60, 60)) if step else 0)
        a = kit[drum][which % len(kit[drum])] * LEVEL[drum] * velocity
        lanes[LANE[drum], at : at + len(a)] += a[: n + RATE - at]
    dry = lanes.sum(0)
    seconds = np.arange(round(0.42 * RATE)) / RATE
    room = np.random.default_rng(3).standard_normal((len(seconds), 2)) * np.exp(-seconds / 0.085)[:, None]
    early, full = round(0.004 * RATE), round(0.010 * RATE)
    room[:early] = 0
    room[early:full] *= np.hanning(2 * (full - early))[: full - early][:, None]
    room = signal.sosfilt(signal.butter(2, [75, 7500], "bandpass", fs=RATE, output="sos"), room, axis=0)
    room /= np.sqrt((room**2).sum(0))
    lanes[7] = np.stack([signal.fftconvolve(dry[:, c], room[:, c])[: len(dry)] for c in (0, 1)], 1) * 0.36 * 0.35
    lanes = lanes[:, :n] + np.pad(lanes[:, n:], ((0, 0), (0, n - RATE), (0, 0)))  # the loop's end rings into its start
    mix = lanes.sum(0)
    peak = abs(mix).max()
    tape = np.tanh(mix / peak * 1.35) / np.tanh(1.35)
    # What the tape added belongs to each drum by how loud it was just then.
    share = np.stack([np.sqrt(signal.fftconvolve((a**2).mean(1), np.ones(240) / 240, "same").clip(0)) for a in lanes])
    share = (share + 1e-9) / (share + 1e-9).sum(0)
    lanes = lanes / peak + share[:, :, None] * (tape - mix / peak)
    level = 10 ** (-1.2 / 20) / abs(tape).max()
    return tape * level, lanes * level


# F sharp minor: untuned, the break's snare rings loudest on B, which is in none of these chords. Four semitones up it
# rings loudest on F sharp, which is in all of them (`weigh.py` measures both).
CHORDS = [(42, 54, 57, 61, 64, 66), (38, 54, 57, 62, 64, 66), (45, 52, 57, 61, 66, 69), (38, 54, 57, 62, 64, 69)]
ROOTS = [30, 38, 33, 38]


def music():
    chords = [(8 * n, 7.9, key, 0.8) for n, chord in enumerate(CHORDS) for key in chord[1:]]
    bass = []
    for n, root in enumerate(ROOTS):
        bass += [(8 * n, 2.4, root, 0.9), (8 * n + 3, 0.9, root, 0.7), (8 * n + 4.5, 2.9, root, 0.9)]
    return {
        "pad": loud(play("hba-2x9", "43-saw-stack-cathedral", chords, 32, bpm=BPM), -20),
        "bass": loud(play("subprint", "14-bristol-chest-roller", bass, 32, bpm=BPM), -19),
    }


if __name__ == "__main__":
    STEMS.mkdir(parents=True, exist_ok=True)
    whole, lanes = fused()
    sf.write(STEMS / "Funky break.wav", whole, RATE, "PCM_24")
    sf.write(STEMS / "The fill.wav", whole[48 * STEP :], RATE, "PCM_24")  # its last bar
    np.save(STEMS / "truth.npy", lanes.astype("f4"))
    for name, a in ({"break": whole} | music()).items():
        if name != "break":
            sf.write(STEMS / f"{name}.wav", a, RATE, "PCM_24")
        print(
            f"{name:6} {len(a) / RATE:5.1f} s {METER.integrated_loudness(a):6.1f} LUFS, peak {db(abs(a).max()):5.1f} dB"
        )
