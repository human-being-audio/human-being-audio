#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Delaunay's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a crystalline Voronoi tessellation inside a precision square frame: three primary facets meeting
at an asymmetric junction with their acoustic seed nodes, and a stepped-back secondary ridge dividing the
upper terrain. The editor draws the same mark in code (ui/src/mark.h), constant for constant.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 26.0
INNER_STROKE = 22.0
HALF = STROKE / 2.0
EDGE = brand.MARK - HALF
DOT_R = 17.0


def mark(pen: brand.Pen) -> str:
    # Outer precision geometric frame touching the 334-unit square cleanly.
    outer = f"M{HALF:g},{HALF:g} L{EDGE:g},{HALF:g} L{EDGE:g},{EDGE:g} L{HALF:g},{EDGE:g} Z"
    # Primary Voronoi triple-junction ridges radiating from (152, 178) to three frame walls.
    jx, jy = 152.0, 178.0
    ridge_a = f"M{jx:g},{jy:g} L112,{HALF:g}"
    ridge_b = f"M{jx:g},{jy:g} L{EDGE:g},124"
    ridge_c = f"M{jx:g},{jy:g} L196,{EDGE:g}"
    # Stepped-back secondary tessellation facet ridge on the left quadrant.
    ridge_sub = f"M{HALF:g},216 L{jx:g},{jy:g}"
    body = (
        pen.stroke(outer, STROKE)
        + pen.stroke(ridge_sub, INNER_STROKE, faded=True)
        + pen.stroke(ridge_a, INNER_STROKE)
        + pen.stroke(ridge_b, INNER_STROKE)
        + pen.stroke(ridge_c, INNER_STROKE)
        + pen.dot(82.0, 118.0, DOT_R)
        + pen.dot(226.0, 88.0, DOT_R, faded=True)
        + pen.dot(246.0, 238.0, DOT_R)
    )
    return body


if __name__ == "__main__":
    brand.build(ROOT / "brand", "tessera", "delaunay", mark, "Tessera")
    print("Delaunay logos and icons written")
