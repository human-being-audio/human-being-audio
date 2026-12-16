#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Backplane's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a 3-lane split-and-rejoin bus manifold (Sines / Transients / Noise) with three
parallel processing nodes inside a 334-unit square. Run after changing: brand/build.py
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap


def mark(pen: brand.Pen) -> str:
    """Three-lane split-and-rejoin modular bus manifold."""
    # Center rail (Transients / Mid bus), stepped back for depth
    mid_left = pen.stroke("M 42 167 L 134 167", 24.0, faded=True)
    mid_right = pen.stroke("M 200 167 L 292 167", 24.0, faded=True)
    # Upper & lower split-and-rejoin rails, cleanly broken at each processing ring
    top_left = pen.stroke("M 42 167 C 88 167, 94 68, 134 68", 24.0, faded=False)
    top_right = pen.stroke("M 200 68 C 240 68, 246 167, 292 167", 24.0, faded=False)
    bot_left = pen.stroke("M 42 167 C 88 167, 94 266, 134 266", 24.0, faded=False)
    bot_right = pen.stroke("M 200 266 C 240 266, 246 167, 292 167", 24.0, faded=False)
    # Input split node, output sum node, and three module bus nodes
    in_node = pen.dot(42.0, 167.0, 26.0, faded=False)
    out_node = pen.dot(292.0, 167.0, 26.0, faded=False)
    top_node = pen.ring(167.0, 68.0, 28.0, 20.0, faded=False)
    mid_node = pen.dot(167.0, 167.0, 28.0, faded=False)
    bot_node = pen.ring(167.0, 266.0, 28.0, 20.0, faded=False)
    return (
        mid_left
        + mid_right
        + top_left
        + top_right
        + bot_left
        + bot_right
        + in_node
        + out_node
        + top_node
        + mid_node
        + bot_node
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "bench", "backplane", mark, "Bench")
    print("Backplane logos and icons written")
