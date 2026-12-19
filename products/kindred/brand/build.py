#!/usr/bin/env -S uv run --quiet
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Kindred's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the map's own picture of a choice: the pinned sound, a dot in its ring, in full ink, and two of its
kin stepped back, the nearer one larger. Their ink touches the square. The editor draws the same mark in code
(ui/Brand.h), constant for constant. Run it after changing the mark: brand/build.py
"""

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent

RING = 30.0  # the pin's ring
PIN = 112.0  # its radius, at the stroke's centre
CORE = 46.0  # the pinned dot
NEAR = 56.0  # the nearer of its kin
FAR = 34.0  # the farther one

PIN_X, PIN_Y = PIN + RING / 2, brand.MARK - PIN - RING / 2
NEAR_X, NEAR_Y = brand.MARK - NEAR, NEAR
FAR_X, FAR_Y = brand.MARK - FAR, brand.MARK - FAR


def mark(pen: brand.Pen) -> str:
    return (
        pen.ring(PIN_X, PIN_Y, PIN, RING)
        + pen.dot(PIN_X, PIN_Y, CORE)
        + pen.dot(NEAR_X, NEAR_Y, NEAR, faded=True)
        + pen.dot(FAR_X, FAR_Y, FAR, faded=True)
    )


for x, y, r in ((NEAR_X, NEAR_Y, NEAR), (FAR_X, FAR_Y, FAR)):
    assert math.hypot(x - PIN_X, y - PIN_Y) - PIN - RING / 2 - r >= RING, "kin stand a ring's width off the pin"

if __name__ == "__main__":
    brand.build(ROOT / "brand", "kindred", "kindred", mark, "Kindred")
    print("Kindred logos and icons written")
