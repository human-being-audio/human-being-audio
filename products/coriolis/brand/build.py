#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Orbit Tension's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a Coriolis vortex: two opposing logarithmic spiral arms curving around a central
orbital core, primary arm in full ink and counter-arm stepped back in faded ink.
The editor draws the same mark in code (ui/src/mark.h), constant for constant.
Run it after changing the mark:
  products/coriolis/brand/build.py
"""
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 26.0
R_INNER = 34.0
R_OUTER = 152.0
ARM_STEPS = 24
ARM_SWEEP = 1.25 * math.pi


def spiral_path(cx: float, cy: float, angle_offset: float) -> str:
    pts = []
    for i in range(ARM_STEPS + 1):
        t = i / ARM_STEPS
        theta = angle_offset + t * ARM_SWEEP
        r = R_INNER + (R_OUTER - R_INNER) * (t ** 1.15)
        x = cx + r * math.cos(theta)
        y = cy + r * math.sin(theta)
        pts.append(f"{'M' if i == 0 else 'L'}{x:.2f},{y:.2f}")
    return " ".join(pts)


def mark(pen: brand.Pen) -> str:
    cx = brand.MARK / 2.0
    cy = brand.MARK / 2.0
    arm_a = pen.stroke(spiral_path(cx, cy, -0.35 * math.pi), STROKE, faded=False)
    arm_b = pen.stroke(spiral_path(cx, cy, 0.65 * math.pi), STROKE * 0.86, faded=True)
    core_r = 26.0
    core = pen.stroke(
        f"M{cx - core_r:g},{cy:g} A{core_r:g},{core_r:g} 0 1 0 {cx + core_r:g},{cy:g} "
        f"A{core_r:g},{core_r:g} 0 1 0 {cx - core_r:g},{cy:g} Z",
        STROKE * 0.72,
        faded=False,
    )
    return arm_a + arm_b + core


if __name__ == "__main__":
    brand.build(ROOT / "brand", "coriolis", "orbit tension", mark, "Coriolis")
    print("Orbit Tension logos and icons written")
