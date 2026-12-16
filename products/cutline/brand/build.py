#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Cutline's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a bar of the grid, four steps by four lanes, with the steps on its rising diagonal lit: the cut line is
made of steps. Run it after changing the mark: brand/build.py
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap


def mark(pen: brand.Pen) -> str:
    """A bar of the grid, four steps by four lanes, a step back; the steps on the rising diagonal lit: the cut line."""
    c = brand.MARK / 2
    pitch = (brand.MARK - 2 * 36.0) / 3.0  # the outer dots' ink touches the square
    dots = []
    for row in range(4):
        for col in range(4):
            lit = col == 3 - row
            x, y = c + (col - 1.5) * pitch, c + (row - 1.5) * pitch
            dots.append(pen.dot(x, y, 36.0 if lit else 24.0, faded=not lit))
    return "".join(dots)


if __name__ == "__main__":
    brand.build(ROOT / "brand", "cutline", "cutline", mark, "Cutline")
    print("Cutline logos and icons written")
