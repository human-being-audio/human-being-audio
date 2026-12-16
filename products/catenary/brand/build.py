#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Catenary's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a suspended catenary arch anchored between twin architectural tension pillars, crossed by a
counter-phase harmonic nodal curve with focal resonance nodes at the suspension anchors and central vertex.
The editor draws the same mark in code (ui/src/mark.h), constant for constant.
"""

import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 26.0
INNER_STROKE = 19.0
HALF = STROKE / 2.0
C = brand.MARK / 2.0
LEFT_X = 36.0
RIGHT_X = brand.MARK - 36.0
TOP_Y = 74.0
BOT_Y = 268.0
DOT_R = 18.0


def _catenary_path(x0: float, x1: float, y_anchor: float, sag: float, steps: int = 24) -> str:
    # Exact hyperbolic cosine curve y(u) = y_anchor + sag * (1 - (cosh(k*u) - 1)/(cosh(k) - 1)) for u in [-1, 1]
    k = 1.65
    denom = math.cosh(k) - 1.0
    pts = []
    for i in range(steps + 1):
        u = -1.0 + 2.0 * i / steps
        x = 0.5 * (x0 + x1) + 0.5 * (x1 - x0) * u
        y = y_anchor + sag * (1.0 - (math.cosh(k * u) - 1.0) / denom)
        pts.append(f"{x:.2f},{y:.2f}")
    return "M" + " L".join(pts)


def _harmonic_path(x0: float, x1: float, y_mid: float, amp: float, steps: int = 24) -> str:
    pts = []
    for i in range(steps + 1):
        t = i / steps
        x = x0 + (x1 - x0) * t
        y = y_mid - amp * math.sin(math.pi * t) * math.cos(math.pi * t) * 1.45
        pts.append(f"{x:.2f},{y:.2f}")
    return "M" + " L".join(pts)


def mark(pen: brand.Pen) -> str:
    left_pillar = f"M{LEFT_X:g},{TOP_Y:g} L{LEFT_X:g},{BOT_Y:g}"
    right_pillar = f"M{RIGHT_X:g},{TOP_Y:g} L{RIGHT_X:g},{BOT_Y:g}"
    main_arc = _catenary_path(LEFT_X, RIGHT_X, TOP_Y + 8.0, 152.0)
    upper_arc = _catenary_path(LEFT_X, RIGHT_X, BOT_Y - 12.0, -118.0)
    nodal_wave = _harmonic_path(LEFT_X, RIGHT_X, C + 6.0, 62.0)
    return (
        pen.stroke(left_pillar, INNER_STROKE, faded=True)
        + pen.stroke(right_pillar, INNER_STROKE, faded=True)
        + pen.stroke(upper_arc, INNER_STROKE, faded=True)
        + pen.stroke(nodal_wave, INNER_STROKE, faded=True)
        + pen.stroke(main_arc, STROKE)
        + pen.dot(LEFT_X, TOP_Y + 8.0, DOT_R)
        + pen.dot(RIGHT_X, TOP_Y + 8.0, DOT_R)
        + pen.dot(C, TOP_Y + 8.0 + 152.0, DOT_R * 0.92)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "catenary", "catenary", mark, "Catenary")
    print("Catenary logos and icons written")
