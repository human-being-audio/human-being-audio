#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Varactor's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a circular CdS vactrol photocell halo enclosing a 3-pleat West Coast wavefolder transfer curve,
anchored by twin varactor diode contact nodes. The editor draws the same mark in code (ui/src/mark.h),
constant for constant.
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
RING_R = 130.0
LEFT_X = 36.0
RIGHT_X = brand.MARK - 36.0
DOT_R = 17.5


def _circle_path(cx: float, cy: float, r: float, steps: int = 36) -> str:
    pts = []
    for i in range(steps + 1):
        a = 2.0 * math.pi * i / steps
        pts.append(f"{cx + r * math.cos(a):.2f},{cy + r * math.sin(a):.2f}")
    return "M" + " L".join(pts) + " Z"


def _pleat_path(x0: float, x1: float, cy: float, amp: float, steps: int = 36) -> str:
    pts = []
    for i in range(steps + 1):
        t = i / steps
        x = x0 + (x1 - x0) * t
        # Zero-anchored West Coast 3-pleat wavefolder silhouette: starts & ends cleanly at diode nodes
        env = math.sin(math.pi * t)
        y = cy - amp * math.sin(4.0 * math.pi * t) * (0.45 + 0.55 * env)
        pts.append(f"{x:.2f},{y:.2f}")
    return "M" + " L".join(pts)


def mark(pen: brand.Pen) -> str:
    outer_ring = _circle_path(C, C, RING_R)
    inner_ring = _circle_path(C, C, RING_R * 0.64)
    axis = f"M{LEFT_X:g},{C:g} L{RIGHT_X:g},{C:g}"
    pleat = _pleat_path(LEFT_X + 10.0, RIGHT_X - 10.0, C, 96.0)
    return (
        pen.stroke(outer_ring, INNER_STROKE, faded=True)
        + pen.stroke(inner_ring, INNER_STROKE * 0.78, faded=True)
        + pen.stroke(axis, INNER_STROKE * 0.65, faded=True)
        + pen.stroke(pleat, STROKE)
        + pen.dot(LEFT_X + 10.0, C, DOT_R)
        + pen.dot(RIGHT_X - 10.0, C, DOT_R)
        + pen.dot(C, C, DOT_R * 0.72)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "varactor", "varactor", mark, "Varactor")
    print("Varactor logos and icons written")
