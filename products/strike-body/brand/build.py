#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Strike Body's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the struck head: the drum's rim, its first nodal circle a step back, and a dot where it is
struck, between the two (Strike Pos). Run it after changing the mark: brand/build.py
"""
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 30.0


def mark(pen: brand.Pen) -> str:
    c = brand.MARK / 2
    rim = c - STROKE / 2                 # the rim's ink touches the square
    nodal = rim * 0.45                   # the first nodal circle
    at = (rim + nodal) / 2               # struck between the two, clear of both
    dot = (rim - nodal - STROKE) / 2 - 7.0
    angle = math.radians(-45.0)
    return (pen.ring(c, c, rim, STROKE) + pen.ring(c, c, nodal, STROKE, faded=True)
            + pen.dot(c + at * math.cos(angle), c + at * math.sin(angle), dot))


if __name__ == "__main__":
    brand.build(ROOT / "brand", "strike-body", "strike body", mark, "StrikeBody")
    print("Strike Body logos and icons written")
