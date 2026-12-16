#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Pairwise's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the diptych itself: two arched panels hinged side by side, the first in full ink and the second
stepped back, as Filter 2 stands behind Filter 1. Their ink touches the square. The editor draws the same mark in
code (ui/src/mark.h), constant for constant. Run it after changing the mark:
brand/build.py
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 30.0  # a panel's frame
PANEL = 131.0  # a panel's width, at its stroke's centre; its arch is half of it
HINGE = 12.0  # between the panels' ink


def mark(pen: brand.Pen) -> str:
    half, arch = STROKE / 2, PANEL / 2
    top, bottom = half, brand.MARK - half
    body = ""
    for index, left in enumerate((half, half + PANEL + STROKE + HINGE)):
        right = left + PANEL
        body += pen.stroke(
            f"M{left:g},{bottom:g} L{left:g},{top + arch:g} A{arch:g},{arch:g} 0 0 1 "
            f"{right:g},{top + arch:g} L{right:g},{bottom:g} Z",
            STROKE,
            faded=index == 1,
        )
    return body


assert STROKE / 2 + PANEL + STROKE + HINGE + PANEL + STROKE / 2 == brand.MARK, "the panels fill the square"

if __name__ == "__main__":
    brand.build(ROOT / "brand", "diptych", "pairwise", mark, "Diptych")
    print("Pairwise logos and icons written")
