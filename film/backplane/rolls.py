"""Cut the raw 4K takes into clips: `<take>-editor` is the plug-in alone (1280 x 800 points at 2x) and `<take>-live` the
whole Live window (1920 x 989). Time zero is bar 1, except in `start`, which is filmed with Live stopped.

Run: rolls.py [take ...]
"""

import sys

from racks import FILM, WORK

# isort: split
from filmed import FOLDERS, LIVE, badge, bar_one, cut, editor  # racks puts phase-weld on the path

TAKES, OUT = WORK / "takes", FILM / "public/bp"
# take: (editor's left edge in pixels or None, seconds to keep, whether it plays from bar 1)
CLIPS = {
    "loop": (1240, 76, True),
    "drums": (1240, 46, True),
    "bass": (1240, 46, True),
    "deep": (1240, 46, True),
    "song": (1240, 40, True),
    "song-live": (None, 40, True),
    "start": (1268, 62, False),
}


def views(name):
    left, seconds, plays = CLIPS[name]
    start = bar_one(TAKES, name) if plays else 0.0
    chains = {name if left is None else f"{name}-live": LIVE}
    if left is not None:
        chains[f"{name}-editor"] = editor(left)
        chains[f"{name}-live"] += f",{badge(left)}" + ("" if plays else f":enable='gte(t,6.1)',{FOLDERS}")
    if name == "song":  # its wide view is a take of its own, with the notes in sight
        del chains["song-live"]
    for view, chain in chains.items():
        cut(TAKES / f"{name}.mov", start, seconds, chain, OUT / f"{view}.mp4")
    print(name, f"from {start:.3f} s", list(chains), flush=True)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for take in sys.argv[1:] or CLIPS:
        views(take)
