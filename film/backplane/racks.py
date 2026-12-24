"""The Backplane walkthrough's parts, the settings each demo plays and the Live sets that hold them.

Everything runs at 171.43 BPM, so a bar is 1.4 s and 42 film frames. Beats and bars here count from zero. The settings
are written once, in the plug-in's own words: `bench` plays them through the engine and `rack` puts them in Live.
"""

import json
import subprocess
import sys
from pathlib import Path

import numpy as np
import pyloudnorm
import soundfile as sf
from scipy import signal

FILM = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(FILM / "phase-weld"))

from cut import captions as captions  # noqa: E402
from lab import PRODUCTS, RATE, db, play  # noqa: E402
from live_set import Set as Set  # noqa: E402

WORK = Path.home() / ".cache/hba-media/work/backplane"
STEMS = FILM / "build/backplane/stems"
BENCH = FILM / "build/learn/audio/bin/rack-bench"
METER = pyloudnorm.Meter(RATE)
BPM, BEAT, BAR = 171.428571, 16800, 4
BLUE, AMBER, GREEN, ROSE, SAND = 23, 3, 20, 13, 1
PLAIN = "01-stn-surgical-sculpt"  # its own modules, routes and motion are all taken out by CLEAN
SPECS = {p["id"]: p for p in json.loads((PRODUCTS / "backplane/docs/parameters.json").read_text())["parameters"]}
MODULES = SPECS["laneAMod1"]["choices"]

CLEAN = dict(
    mix=1.0,
    busFeedback=0.0,
    filterHz=18000.0,
    filterRes=0.1,
    toneTilt=0.0,
    width=1.0,
    subShield=False,
    limit=False,
    motion=0.0,
    perfX=0.0,
    perfY=0.0,
    outputGain=0.0,
    mod1On=False,
    mod2On=False,
    splitFocus=0.55,
) | {
    f"lane{lane}{key}": value
    for lane in "ABC"
    for key, value in dict(Mod1="Bypass", Mod2="Bypass", Gain=0.0, Width=1.0, Mute=False, Solo=False).items()
}


def slot(lane, module, amt, tone, char, gain=0.0, place=1):
    return {
        f"lane{lane}Mod{place}": module,
        f"lane{lane}Amt{place}": amt,
        f"lane{lane}Tone{place}": tone,
        f"lane{lane}Char{place}": char,
        f"lane{lane}Gain": gain,
    }


def loud(a, lufs):
    return a * 10 ** ((lufs - METER.integrated_loudness(a)) / 20)


def number(key, value):
    """A value as the session keeps it: a choice by its place in the list, a switch as 0 or 1."""
    if isinstance(value, bool):
        return float(value)
    return float(SPECS[key]["choices"].index(value)) if isinstance(value, str) else float(value)


def share(key, value):
    """A value as Live automates it, from 0 to 1. Every control automated here is linear."""
    if "choices" in SPECS[key]:
        return number(key, value) / (len(SPECS[key]["choices"]) - 1)
    low, high = (LINEAR[key[5:]] if key.startswith("lane") else LINEAR[key])[:2]
    return (value - low) / (high - low)


LINEAR = {"Gain": (-24, 12), "outputGain": (-24, 12)} | dict.fromkeys(
    ("Amt1", "Tone1", "Char1", "mix", "splitFocus"), (0, 1)
)


def steps(points):
    """[(bar, value)] held until the next one, as Live's breakpoints in beats."""
    out = []
    for n, (bar, value) in enumerate(points):
        if n:
            out.append((bar * BAR - 0.01, points[n - 1][1]))
        out.append((bar * BAR, value))
    return out


def bench(track, state, moves=None, notes=None, curve=None):
    """The same settings and moves through the engine: the sound, then each lane's level and spectrum."""
    patch = json.loads((PRODUCTS / f"backplane/presets/{PLAIN}.json").read_text())
    patch |= CLEAN | state | {"modMatrix": []}
    if curve:
        patch["lutCurve"] = curve
    second = 60 / BPM
    lanes = {k: [(at * second, number(k, v)) for at, v in points] for k, points in (moves or {}).items()}
    held = [(at * second, length * second, key) for at, length, key in notes or []]
    job = dict(preset=patch, frames=len(track), lanes=lanes, bpm=BPM, notes=held)
    raw = subprocess.run(
        [BENCH], input=(json.dumps(job) + "\n").encode() + track.astype("f4").tobytes(), capture_output=True, check=True
    ).stdout
    split = track.size * 4
    rows = np.frombuffer(raw[split:], "f4").reshape(-1, 197)
    return np.frombuffer(raw[:split], "f4").reshape(-1, 2).astype(float), dict(
        t=rows[:, 0], level=rows[:, 2:5], spectrum=rows[:, 5:].reshape(-1, 3, 64)
    )


def rack(live, track, name, state, moves=None, curve=None, window=(620, 215)):
    values = {k: number(k, v) for k, v in (CLEAN | state).items()}
    lines = {k: [(at, share(k, v)) for at, v in points] for k, points in (moves or {}).items()}
    extra = {"BackplanePresetName": name} | ({"lutCurve": json.dumps(curve)} if curve else {})
    return live.plug_in("backplane", track, PLAIN, values, lines, window=window, routes=[], extra=extra)


# ------------------------------------------------------------------------------------------------ parts, eight bars each

BASS_LINE = [(29, 0), (32, 8), (27, 16), (24, 24)]
DEEP_LINE = [
    (29, 0, 4),
    (29, 4, 4),
    (32, 8, 4),
    (27, 12, 4),
    (29, 16, 4),
    (36, 20, 2),
    (34, 22, 2),
    (32, 24, 4),
    (27, 28, 4),
]
CHORDS = [(41, 53, 60, 63, 68, 72), (37, 53, 60, 63, 68, 72), (44, 51, 60, 63, 67, 70), (39, 51, 58, 62, 67, 70)]
TUNE = [72, 68, 75, 72, 72, 65, 68, 72, 75, 72, 70, 68, 70, 67, 75, 70]


def parts():
    drums = loud(play("cutline", "jungle-break", [], 32, bpm=BPM), -15)
    ride = play("strike-body", "41 Ride Bell Ping", [(0, 0.5, 60, 0.9)], 2, bpm=BPM)
    cymbals = np.zeros_like(drums)
    for k in range(64):
        at = k * BEAT // 2
        clip = ride[: len(drums) - at] * (1.0 if k % 2 == 0 else 0.7)
        cymbals[at : at + len(clip)] += clip
    # A room of filtered noise, 0.9 s to silence, so the loop has the air of a record.
    seconds = np.arange(round(0.55 * RATE)) / RATE
    air = np.random.default_rng(7).standard_normal((len(seconds), 2)) * np.exp(-seconds / 0.13)[:, None]
    air = signal.sosfilt(signal.butter(2, [250, 9000], "bandpass", fs=RATE, output="sos"), air, axis=0)
    air /= np.sqrt((air**2).sum(0))
    wrapped = np.concatenate([drums, drums])
    room = np.stack([signal.fftconvolve(wrapped[:, c], air[:, c])[len(drums) : 2 * len(drums)] for c in (0, 1)], 1)
    deep = play("subprint", "23-speaker-safe-warm-sub", [(at, n - 0.1, k, 0.9) for k, at, n in DEEP_LINE], 32, bpm=BPM)
    deep = signal.sosfilt(signal.butter(6, 75, "lowpass", fs=RATE, output="sos"), deep, axis=0)
    chords = [(8 * n, 7.9, k, 0.8) for n, chord in enumerate(CHORDS) for k in chord[1:]]
    roots = [(8 * n, 7.8, chord[0] - 12, 0.9) for n, chord in enumerate(CHORDS)]
    return {
        "loop": loud(drums + room * 0.55 + cymbals / abs(cymbals).max() * 0.09, -15),
        "reese": loud(
            play("subprint", "14-bristol-chest-roller", [(a, 7.9, k, 0.9) for k, a in BASS_LINE], 32, bpm=BPM), -16
        ),
        "deep": deep * 0.4 / abs(deep).max(),
        "pad": loud(play("hba-2x9", "43-saw-stack-cathedral", chords, 32, bpm=BPM), -21),
        "root": loud(play("subprint", "23-speaker-safe-warm-sub", roots, 32, bpm=BPM), -18),
    }


if __name__ == "__main__":
    STEMS.mkdir(parents=True, exist_ok=True)
    for name, a in parts().items():
        sf.write(STEMS / f"{name}.wav", a, RATE, "PCM_24")
        print(
            f"{name:6} {len(a) / RATE:5.1f} s {METER.integrated_loudness(a):6.1f} LUFS, peak {db(abs(a).max()):5.1f} dB"
        )
