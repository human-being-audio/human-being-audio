#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Kick Stencil's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the kick on its datum: one decaying cycle that starts on the reference line (a step back) and
returns to it, with a dot where the phase locks. Run it after changing the mark: brand/build.py
"""

import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 30.0


def mark(pen: brand.Pen) -> str:
    datum = 196.0
    x0, x1 = 48.0, 304.0
    points = []
    for i in range(97):
        t = i / 96
        # One cycle of a kick: a tall first lobe, a smaller second one, decaying back to the line.
        y = datum - 168.0 * math.exp(-0.62 * t) * math.sin(2.0 * math.pi * t)
        points.append(f"{x0 + (x1 - x0) * t:.2f},{y:.2f}")
    wave = "M" + " L".join(points)
    line = f"M{STROKE / 2:g},{datum:g} H{brand.MARK - STROKE / 2:g}"
    return pen.stroke(line, STROKE, faded=True) + pen.stroke(wave, STROKE) + pen.dot(x0, datum, STROKE)


if __name__ == "__main__":
    brand.build(ROOT / "brand", "datum", "kick stencil", mark, "Datum")
    print("Kick Stencil logos and icons written")
