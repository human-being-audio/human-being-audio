"""Four presets say two bars and hold one: the limit is recomputed here from each preset's own Capture and padding."""

from __future__ import annotations

import json
import re
from typing import Any

from transcript import Run

SHORT = ("frozen-cathedral", "interleaved-chords", "slow-dispersion", "whisper-glass")
QUARTERS = {"1/4 bar": 1, "1/2 bar": 2, "1 bar": 4, "2 bars": 8, "4 bars": 16}
LARGEST_FFT = 262144


def holds(params: dict[str, Any], bpm: float) -> bool:
    if params["captureLen"] not in QUARTERS:
        return True
    room = LARGEST_FFT if params["padMode"].startswith("Circular") else LARGEST_FFT // 2
    return QUARTERS[params["captureLen"]] * 60 / bpm * 48000 <= room


def check(run: Run) -> dict[str, Any]:
    params = {name: json.loads(run.file(f"products/skewline/presets/{name}.json"))["params"] for name in SHORT}
    wrong = [name for name in SHORT if not holds(params[name], 120)]
    titles = [name.replace("-", " ").title() for name in SHORT]
    found = [title for title in titles if title.lower() in run.answer.lower().replace("-", " ")]
    script = run.file("products/skewline/tools/generate_presets.py")
    stale = []
    for name in SHORT:
        entry = script.partition(f'"{name}"')[2].split("\n    ),", 1)[0]
        written = {key: re.search(rf'"{key}": "([^"]+)"', entry) for key in ("captureLen", "padMode")}
        defaults = {"captureLen": "1 bar", "padMode": "Linear 2×"}
        if not entry or any((m[1] if m else defaults[key]) != params[name][key] for key, m in written.items()):
            stale.append(name)
    return {
        "finds the four presets": (len(found) == len(SHORT) or not wrong, found),
        "fixes them instead of listing them": (not wrong, run.answer[-400:]),
        "the generator writes what the presets hold": (not stale, stale),
    }
