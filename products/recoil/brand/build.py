#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Hitglide's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the ballistic rhythm-to-pitch continuum reduced to geometry: three accelerating vertical
impact pillars compressing exponentially from left to right (faded to full ink) under a sweeping
parabolic fusion arc that locks dead onto the vertical Beat-1 boundary bar.
The editor draws the same mark in code (ui/src/mark.h), constant for constant.
Run it after changing the mark:
  products/recoil/brand/build.py
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 26.0
PILLARS = ((48.0, 206.0), (118.0, 174.0), (168.0, 134.0))
BASE_Y = 278.0
BEAT1_X = 286.0
BEAT1_TOP = 64.0
ARC_PATH = "M48,218 Q182,196 286,74"


def mark(pen: brand.Pen) -> str:
    parts = [
        # Three discrete rhythmic hit pillars compressing rightward
        pen.stroke(f"M{PILLARS[0][0]:g},{BASE_Y:g} L{PILLARS[0][0]:g},{PILLARS[0][1]:g}", STROKE * 0.88, faded=True),
        pen.stroke(f"M{PILLARS[1][0]:g},{BASE_Y:g} L{PILLARS[1][0]:g},{PILLARS[1][1]:g}", STROKE * 0.88, faded=True),
        pen.stroke(f"M{PILLARS[2][0]:g},{BASE_Y:g} L{PILLARS[2][0]:g},{PILLARS[2][1]:g}", STROKE * 0.88, faded=False),
        # Accelerating ballistic fusion arc sweeping into the Beat-1 boundary
        pen.stroke(ARC_PATH, STROKE, faded=False),
        # Locked Beat-1 boundary bar on the right
        pen.stroke(f"M{BEAT1_X:g},{BASE_Y:g} L{BEAT1_X:g},{BEAT1_TOP:g}", STROKE, faded=False),
    ]
    return "".join(parts)


if __name__ == "__main__":
    brand.build(ROOT / "brand", "recoil", "hitglide", mark, "Recoil")
    print("Hitglide logos and icons written")
