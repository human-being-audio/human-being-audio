#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Prism Vein's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the prism at work: one beam enters the left face of a prism (a step back), a dot where it meets the
glass, and leaves the right face as three veins of light fanning apart, the chord's partials. The beam runs through
the middle of the square and of both faces; the middle vein carries straight on. ui/src/mark_geometry.h holds the same
geometry for the editor's top bar. Run it after changing the mark: brand/build.py
"""
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 30.0
BASE, HEIGHT = 150.0, 176.0  # the prism, standing on its base, centred on the beam's line
APEX = 140.0                 # the apex's x: left of centre, so the veins run long
DOT = 27.0                   # where the beam meets the prism
CLEAR = 34.0                 # how far the veins start off the right face (just clear of its ink)
ALONG = 50.0                 # the outer veins' starts, either side of the middle one along the face
FAN = 17.0                   # degrees between the veins


def mark(pen: brand.Pen) -> str:
    c = brand.MARK / 2
    top, base = c - HEIGHT / 2, c + HEIGHT / 2
    prism = f"M{APEX:g},{top:g} L{APEX - BASE / 2:g},{base:g} L{APEX + BASE / 2:g},{base:g} Z"
    face = math.hypot(BASE / 2, HEIGHT)
    down = (BASE / 2 / face, HEIGHT / face)        # along the right face, away from the apex
    entry = APEX - BASE / 4                        # the left face's middle
    out = APEX + BASE / 4 + CLEAR * face / HEIGHT  # level with the right face's middle, just clear of it
    end = brand.MARK - STROKE / 2
    body = pen.stroke(prism, STROKE, faded=True) + pen.stroke(f"M{STROKE / 2:g},{c:g} H{entry:g}", STROKE)
    for k in (-1, 0, 1):
        x, y = out + k * ALONG * down[0], c + k * ALONG * down[1]
        y1 = y + (end - x) * math.tan(math.radians(k * FAN))
        body += pen.stroke(f"M{x:.2f},{y:.2f} L{end:g},{y1:.2f}", STROKE)
    return body + pen.dot(entry, c, DOT)


if __name__ == "__main__":
    brand.build(ROOT / "brand", "prism-vein", "prism vein", mark, "PrismVein")
    print("Prism Vein logos and icons written")
