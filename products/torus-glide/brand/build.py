#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Torus Glide's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the Shepard-Risset climb: a pitch that rises round the loop and never arrives. A faded ring is the
loop; inside it a spiral climbs outward through one and a quarter turns, and a dot rides its outer end, where
the partial reaches the bell's edge and is handed back to the bottom. Run it after changing the mark:
brand/build.py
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
    rim = c - STROKE / 2                  # the loop's ink touches the square
    inner, outer = rim * 0.18, rim * 0.66  # the climb, clear of the loop
    turns = 1.25
    start = math.radians(90.0)            # from the top, climbing clockwise on screen
    points = []
    steps = 160
    for i in range(steps + 1):
        t = i / steps
        r = inner + (outer - inner) * t
        a = start - 2.0 * math.pi * turns * t
        points.append(f"{c + r * math.cos(a):.2f},{c - r * math.sin(a):.2f}")
    climb = "M" + " L".join(points)
    end = start - 2.0 * math.pi * turns
    return (pen.ring(c, c, rim, STROKE, faded=True) + pen.stroke(climb, STROKE)
            + pen.dot(c + outer * math.cos(end), c - outer * math.sin(end), STROKE * 0.95))


if __name__ == "__main__":
    brand.build(ROOT / "brand", "torus-glide", "torus glide", mark, "TorusGlide")
    print("Torus Glide logos and icons written")
