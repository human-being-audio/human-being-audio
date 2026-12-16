#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Hatflux's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a top-down lathed bronze cymbal profile: concentric outer rim and inner bell dome rings
intersected by a crisp diagonal stick-strike axis and three floating metallic sistrum beads.
The editor draws the same mark in code (ui/src/mark.h), constant for constant.
"""

import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 26.0
INNER_STROKE = 18.0
C = brand.MARK / 2.0
OUTER_R = 132.0
BELL_R = 54.0
BAR_INSET = 42.0
DOT_R = 17.5


def _circle_path(cx: float, cy: float, r: float, steps: int = 40) -> str:
    pts = []
    for i in range(steps + 1):
        a = 2.0 * math.pi * i / steps
        pts.append(f"{cx + r * math.cos(a):.2f},{cy + r * math.sin(a):.2f}")
    return "M" + " L".join(pts) + " Z"


def mark(pen: brand.Pen) -> str:
    outer_ring = _circle_path(C, C, OUTER_R)
    lathe_ring = _circle_path(C, C, OUTER_R * 0.72)
    bell_ring = _circle_path(C, C, BELL_R)
    # Twin parallel sistrum metallic crossbars angled slightly across the bell
    x0 = BAR_INSET
    x1 = brand.MARK - BAR_INSET
    y_top = C - 36.0
    y_bot = C + 36.0
    bar1 = f"M{x0:g},{y_top:g} L{x1:g},{y_top:g}"
    bar2 = f"M{x0:g},{y_bot:g} L{x1:g},{y_bot:g}"
    return (
        pen.stroke(outer_ring, STROKE)
        + pen.stroke(lathe_ring, INNER_STROKE * 0.72, faded=True)
        + pen.stroke(bell_ring, INNER_STROKE, faded=True)
        + pen.stroke(bar1, INNER_STROKE * 0.90)
        + pen.stroke(bar2, INNER_STROKE * 0.90)
        + pen.dot(C - 64.0, y_top, DOT_R)
        + pen.dot(C + 64.0, y_bot, DOT_R)
        + pen.dot(C, C, DOT_R * 0.85)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "sistrum", "hatflux", mark, "Sistrum")
    print("Hatflux logos and icons written")
