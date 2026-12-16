#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Nitride's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a faceted octahedral halide crystal touching the 334-unit square at its four cardinal points:
an outer diamond silhouette, twin internal crystal cleavage ridges giving three-dimensional depth, a stepped-back
equatorial horizon, and two refractive focal nodes for the dual filter poles. The editor draws the same mark in
code (ui/src/mark.h), constant for constant.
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
LEFT_NODE = 114.0
RIGHT_NODE = 220.0
DOT_R = 18.0


def mark(pen: brand.Pen) -> str:
    outer = f"M{C:g},{HALF:g} L{EDGE:g},{C:g} L{C:g},{EDGE:g} L{HALF:g},{C:g} Z"
    equator = f"M{HALF:g},{C:g} L{EDGE:g},{C:g}"
    facet_left = f"M{C:g},{HALF:g} L{LEFT_NODE:g},{C:g} L{C:g},{EDGE:g}"
    facet_right = f"M{C:g},{HALF:g} L{RIGHT_NODE:g},{C:g} L{C:g},{EDGE:g}"
    return (
        pen.stroke(equator, INNER_STROKE, faded=True)
        + pen.stroke(facet_right, INNER_STROKE, faded=True)
        + pen.stroke(outer, STROKE)
        + pen.stroke(facet_left, INNER_STROKE)
        + pen.dot(LEFT_NODE, C, DOT_R)
        + pen.dot(RIGHT_NODE, C, DOT_R)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "halide", "nitride", mark, "Halide")
    print("Nitride logos and icons written")
