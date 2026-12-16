#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Phase Weld's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a symmetric acoustic force-field: two opposing field arcs parting cleanly around a
phase-locked 0-degree core ring inside a 334-unit square. Run after changing: brand/build.py
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap


def mark(pen: brand.Pen) -> str:
    """Acoustic force-field parting arcs around a phase-locked core."""
    # Outer parting field lines (left and right flow deflected outward around the center source)
    outer_l = pen.stroke("M 66 44 C 24 126, 24 208, 66 290", 24.0, faded=True)
    outer_r = pen.stroke("M 268 44 C 310 126, 310 208, 268 290", 24.0, faded=True)
    # Inner primary field streamlines carving cleanly around the central core
    inner_l = pen.stroke("M 118 46 C 72 124, 72 210, 118 288", 26.0, faded=False)
    inner_r = pen.stroke("M 216 46 C 262 124, 262 210, 216 288", 26.0, faded=False)
    # Phase-locked central emitter ring + 0-degree core dot
    core_ring = pen.ring(167.0, 167.0, 44.0, 20.0, faded=False)
    core_dot = pen.dot(167.0, 167.0, 16.0, faded=False)
    return outer_l + outer_r + inner_l + inner_r + core_ring + core_dot


if __name__ == "__main__":
    brand.build(ROOT / "brand", "conduit", "phase weld", mark, "Conduit")
    print("Phase Weld logos and icons written")
