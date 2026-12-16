#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Lumenverb's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the aperture itself: an outer circular chamber ring in full ink framing an offset
inner shutter iris stepped back in faded ink, with a crisp diagonal aperture slit opening the
chamber. The editor draws the same mark in code (ui/src/mark.h), constant for constant.
Run it after changing the mark:
  products/aperture/brand/build.py
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 28.0
OUTER_R = (brand.MARK - STROKE) / 2.0  # 153.0: touches the 334-unit square cleanly
INNER_R = 82.0
OFFSET_X = 24.0
OFFSET_Y = -12.0


def mark(pen: brand.Pen) -> str:
    cx = brand.MARK / 2.0
    cy = brand.MARK / 2.0
    # Outer chamber ring in full ink
    outer = pen.stroke(
        f"M{cx - OUTER_R:g},{cy:g} A{OUTER_R:g},{OUTER_R:g} 0 1 0 {cx + OUTER_R:g},{cy:g} "
        f"A{OUTER_R:g},{OUTER_R:g} 0 1 0 {cx - OUTER_R:g},{cy:g} Z",
        STROKE,
        faded=False,
    )
    # Offset inner shutter iris in faded ink (suggesting depth and an adjustable aperture door)
    ix = cx + OFFSET_X
    iy = cy + OFFSET_Y
    inner = pen.stroke(
        f"M{ix - INNER_R:g},{iy:g} A{INNER_R:g},{INNER_R:g} 0 1 0 {ix + INNER_R:g},{iy:g} "
        f"A{INNER_R:g},{INNER_R:g} 0 1 0 {ix - INNER_R:g},{iy:g} Z",
        STROKE * 0.85,
        faded=True,
    )
    # Central focal blade across the opening in full ink
    blade = pen.stroke(
        f"M{cx - 72.0:g},{cy + 58.0:g} L{cx + 18.0:g},{cy - 54.0:g}",
        STROKE * 0.82,
        faded=False,
    )
    return outer + inner + blade


if __name__ == "__main__":
    brand.build(ROOT / "brand", "aperture", "lumenverb", mark, "Aperture")
    print("Lumenverb logos and icons written")
