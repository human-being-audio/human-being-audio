#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Afterbar's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the dot grid the editor's masthead paints (About.h): four bars of four steps, with the diagonal that
climbs from the first step of the last bar to the last step of the first in full ink, and the rest a step back.
Run it after changing the mark: brand/build.py
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent

# About.h draws the grid 22.6 px across: dots 4.6 px on the diagonal and 3.6 px elsewhere, 6 px apart.
SCALE = brand.MARK / 22.6
ON = 4.6 / 2 * SCALE
OFF = 3.6 / 2 * SCALE
PITCH = (brand.MARK - 2 * ON) / 3


def mark(pen: brand.Pen) -> str:
    dots = []
    for row in range(4):
        for step in range(4):
            on = step + row == 3
            dots.append(pen.dot(ON + step * PITCH, ON + row * PITCH, ON if on else OFF, faded=not on))
    return "".join(dots)


if __name__ == "__main__":
    brand.build(ROOT / "brand", "afterbar", "afterbar", mark, "Afterbar")
    print("Afterbar logos and icons written")
