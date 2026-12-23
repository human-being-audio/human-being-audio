"""Phase Weld's own readings for the sculpture: gain, parting and both sounds in 24 bands, 30 rows a second."""

import json

import numpy as np
import soundfile as sf

from demos import PAD, STILL
from lab import BUILD, RATE, weld
from weld_parts import STEMS

CLIPS = {
    # name: (track, key, seconds in, seconds, preset, state)
    "carve": (
        "reese",
        "break",
        1.4,
        8,
        "26-neuro-break-carve",
        STILL
        | dict(
            force=-0.9,
            sensitivity=8,
            spread=0.35,
            attackMs=1,
            releaseMs=90,
            duckFloorDb=-24,
            focusLowHz=110,
            focusHighHz=14000,
            sineWeight=1,
            transWeight=1,
            noiseWeight=1,
        ),
    ),
    "part": ("bed", "voice-voice3", 0, 9.4, "01-stereo-parting-halo", PAD | dict(force=-0.3, parting=1)),
    "attract": (
        "chord",
        "melody",
        4,
        8,
        "19-sympathetic-harmonic-weld",
        STILL
        | dict(
            force=1,
            attractCeilDb=12,
            magnetHarm=1,
            magnetGlue=0,
            sensitivity=8,
            spread=0,
            releaseMs=90,
            attackMs=1,
            focusLowHz=250,
            focusHighHz=6000,
            transWeight=1,
            noiseWeight=1,
        ),
    ),
    "lock": ("sub", "kick", 4, 8, "07-zero-deg-kick-sub-lock", STILL | dict(subLock=1)),
}


def preset_values(state):
    """The bench reads a preset file, whose switches are true/false and whose choices are words."""
    return {k: (False if k.endswith("On") else v) for k, v in state.items()}


for name, (track, key, start, seconds, preset, state) in CLIPS.items():
    a, b = (sf.read(STEMS / f"{n}.wav", always_2d=True)[0] for n in (track, key))
    i, n = round(start * RATE), round(seconds * RATE)
    a, b = a[i : i + n], b[i : i + n]
    b = np.vstack([b, np.zeros((max(0, len(a) - len(b)), 2))])[: len(a)]
    _, t = weld(a, b, preset, preset_values(state))
    every = slice(0, None, 10)
    out = {
        k: np.round(t[k][every].astype(float), 3).tolist()
        for k in ("gain", "part", "main", "key", "raw", "locked", "coherence")
    }
    (BUILD / f"{name}.json").write_text(json.dumps(out))
    print(
        name,
        len(out["gain"]),
        "rows; gain",
        np.min(out["gain"]),
        np.max(out["gain"]),
        "part",
        np.max(out["part"]),
        "key",
        np.max(out["key"]),
        "main",
        np.max(out["main"]),
    )
