"""Cut the raw 4K takes into clips: `<take>-editor` is the plug-in alone (1280 x 800 points at 2x) and `<take>-live` the
whole Live window (1920 x 989). Time zero is bar 1, except in the takes filmed with Live stopped.

Run: reels.py [take ...]
"""

import sys
from concurrent.futures import ThreadPoolExecutor

from bones import FILM, WORK
from filmed import FOLDERS, LIVE, badge, bar_one, cut, editor

TAKES, OUT = WORK / "takes", FILM / "public/bb"
LEFT = 1240  # the plug-in's left edge in pixels
# Takes in which its window comes up on the way: its left edge there, and when, in seconds.
COMES_UP = {"start": (1268, 5.6), "route": (LEFT, 18.1)}
# take: (seconds to keep, whether the plug-in is in it, whether it plays from bar 1)
CLIPS = {
    "hook": (32, True, True),
    "lanes": (36, True, True),
    "tune": (46, True, True),
    "ghosts": (40, True, True),
    "kicks": (40, True, True),
    "channel": (42, True, True),
    "snare": (42, False, True),
    "route": (70, True, False),
    "play": (58, True, True),
    "pattern": (58, False, True),
    "fix": (44, True, True),
    "start": (60, True, False),
}


def views(name):
    seconds, plugged, plays = CLIPS[name]
    start = bar_one(TAKES, name) if plays else 0.0
    chains = {f"{name}-live": LIVE}
    if plugged:
        left, opens = COMES_UP.get(name, (LEFT, 0))
        chains = {f"{name}-live": f"{LIVE},{badge(left)}:enable='gte(t,{opens})'", f"{name}-editor": editor(left)}
    if name == "start":  # filmed with Live's browser in sight
        chains["start-live"] += f",{FOLDERS}"
    for view, chain in chains.items():
        cut(TAKES / f"{name}.mov", start, seconds, chain, OUT / f"{view}.mp4")
    print(name, f"from {start:.3f} s", list(chains), flush=True)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    asked = sys.argv[1:] or [name for name in CLIPS if (TAKES / f"{name}.mov").exists()]
    with ThreadPoolExecutor(2) as pool:
        list(pool.map(views, asked))
