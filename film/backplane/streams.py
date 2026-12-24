"""What flows through the Blender board: the loop's three lanes, alone, as Backplane's engine plays them.

Two hundred levels a second over one lap of the loop, dry and with the drives on, for `board.py`.
"""

import json

import numpy as np
import soundfile as sf

from rack_sets import DRIVE, ON
from racks import RATE, STEMS, WORK, bench, slot

STEP = RATE // 200

loop, _ = sf.read(STEMS / "loop.wav")
twice = np.concatenate([loop, loop])


def level(a):
    """The second lap's level, so the first bar holds what the loop's end left ringing."""
    power = np.convolve((a**2).mean(1), np.ones(2 * STEP) / (2 * STEP), "same")[len(loop) :]
    return np.sqrt(power[STEP // 2 :: STEP])


def lanes(state):
    return [level(bench(twice, state | {f"lane{k}Solo": True})[0]) for k in "ABC"]


driven = {}
for k in "ABC":
    driven |= slot(k, *DRIVE, ON[k]) | slot(k, *DRIVE, ON[k], place=2)
out = {}
for name, state in dict(dry={}, driven=driven).items():
    out[name] = dict(lanes=lanes(state), whole=level(bench(twice, state)[0]))
top = max(out["dry"]["whole"].max(), out["driven"]["whole"].max())
for name, rows in out.items():
    print(
        name, "whole", round(float(rows["whole"].max()), 2), "lanes", [round(float(a.max()), 2) for a in rows["lanes"]]
    )
(WORK / "streams.json").write_text(
    json.dumps(
        {
            name: dict(
                lanes=[np.round(a / top, 4).tolist() for a in rows["lanes"]],
                whole=np.round(rows["whole"] / top, 4).tolist(),
            )
            for name, rows in out.items()
        }
    )
)
print(len(out["dry"]["whole"]), "rows for", len(loop) / RATE, "s")
