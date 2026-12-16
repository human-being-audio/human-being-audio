#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Pole Field's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the z-plane the filter lives on: the unit circle as the rim, and inside it one conjugate pair of
poles (crosses) out near the rim, close round from the real axis where a resonance peaks, and one conjugate
pair of zeros (small rings) further round on the other side, each pair mirrored about the real axis. The
editor draws the same mark in code (ui/src/mark.h), constant for constant. Run it after changing the mark:
brand/build.py
"""
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 30.0       # the rim
GLYPH = 24.0        # the poles' crosses and the zeros' rings
POLE_ANGLE = 40.0   # degrees from the positive real axis
POLE_RADIUS = 0.54  # of the rim
CROSS = 20.0        # a cross's half-width
ZERO_ANGLE = 118.0
ZERO_RADIUS = 0.55
RING = 26.0         # a zero's ring, at its stroke's centre


def mark(pen: brand.Pen) -> str:
    c = brand.MARK / 2
    rim = c - STROKE / 2  # the rim's ink touches the square
    body = pen.ring(c, c, rim, STROKE)
    pole, zero = math.radians(POLE_ANGLE), math.radians(ZERO_ANGLE)
    for side in (1.0, -1.0):  # above and below the real axis: each pair is its own mirror
        x, y = c + POLE_RADIUS * rim * math.cos(pole), c - side * POLE_RADIUS * rim * math.sin(pole)
        body += pen.stroke(f"M{x - CROSS:.2f},{y - CROSS:.2f} L{x + CROSS:.2f},{y + CROSS:.2f} "
                           f"M{x + CROSS:.2f},{y - CROSS:.2f} L{x - CROSS:.2f},{y + CROSS:.2f}", GLYPH)
        x, y = c + ZERO_RADIUS * rim * math.cos(zero), c - side * ZERO_RADIUS * rim * math.sin(zero)
        body += pen.ring(x, y, RING, GLYPH)
    return body


if __name__ == "__main__":
    brand.build(ROOT / "brand", "pole-field", "pole field", mark, "PoleField")
    print("Pole Field logos and icons written")
