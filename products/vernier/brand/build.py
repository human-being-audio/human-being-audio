#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Kymogram's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a vernier scale in the 334-unit square: a slide rail across the middle, the main scale's ticks above it
and the slider's ticks below at nine-tenths of their spacing, so the two drift apart from the one pair that lines
up, drawn as a single reading line through both. The editor draws the same mark in code (ui/src/mark.h), constant
for constant.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 26.0
INNER_STROKE = 20.0
HALF = STROKE / 2.0
C = brand.MARK / 2.0
EDGE = brand.MARK - HALF
MAIN_TICKS = (47.0, 107.0, 227.0, 287.0)
SLIDER_TICKS = (59.0, 113.0, 221.0, 275.0)
MAIN_TOP = 58.0
SLIDER_BOTTOM = brand.MARK - MAIN_TOP


def mark(pen: brand.Pen) -> str:
    rail = f"M{HALF:g},{C:g} L{EDGE:g},{C:g}"
    reading = f"M{C:g},{HALF:g} L{C:g},{EDGE:g}"
    body = ""
    for x in MAIN_TICKS:
        body += pen.stroke(f"M{x:g},{MAIN_TOP:g} L{x:g},{C:g}", INNER_STROKE, faded=True)
    for x in SLIDER_TICKS:
        body += pen.stroke(f"M{x:g},{C:g} L{x:g},{SLIDER_BOTTOM:g}", INNER_STROKE, faded=True)
    return body + pen.stroke(rail, STROKE) + pen.stroke(reading, STROKE)


if __name__ == "__main__":
    brand.build(ROOT / "brand", "vernier", "kymogram", mark, "Vernier")
    print("Kymogram logos and icons written")
