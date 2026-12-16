#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Sendust's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a magnetic tape transport reduced to geometry: twin counter-balanced reels (left in full ink,
right stepped back in faded ink) joined by a taut lower oxide ribbon across the record/play head gap.
The editor draws the same mark in code (ui/src/mark.h), constant for constant.
Run it after changing the mark:
  products/remanence/brand/build.py
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 26.0
REEL_R = 76.0
HUB_R = 22.0
OFFSET_X = 76.0
REEL_Y = 128.0
TAPE_Y = 264.0


def _circle_path(cx: float, cy: float, r: float) -> str:
    return (
        f"M{cx - r:g},{cy:g} A{r:g},{r:g} 0 1 0 {cx + r:g},{cy:g} "
        f"A{r:g},{r:g} 0 1 0 {cx - r:g},{cy:g} Z"
    )


def mark(pen: brand.Pen) -> str:
    cx = brand.MARK / 2.0
    lx = cx - OFFSET_X
    rx = cx + OFFSET_X
    # Left supply reel + hub in full ink
    left_reel = pen.stroke(_circle_path(lx, REEL_Y, REEL_R), STROKE, faded=False)
    left_hub = pen.stroke(_circle_path(lx, REEL_Y, HUB_R), STROKE * 0.72, faded=False)
    # Right take-up reel + hub in faded ink
    right_reel = pen.stroke(_circle_path(rx, REEL_Y, REEL_R), STROKE, faded=True)
    right_hub = pen.stroke(_circle_path(rx, REEL_Y, HUB_R), STROKE * 0.72, faded=True)
    # Taut oxide tape ribbon spanning the bottom head path in full ink
    ribbon = pen.stroke(
        f"M{lx - 26.0:g},{TAPE_Y:g} L{rx + 26.0:g},{TAPE_Y:g}",
        STROKE * 0.90,
        faded=False,
    )
    return left_reel + left_hub + right_reel + right_hub + ribbon


if __name__ == "__main__":
    brand.build(ROOT / "brand", "remanence", "sendust", mark, "Remanence")
    print("Sendust logos and icons written")
