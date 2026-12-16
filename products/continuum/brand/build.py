#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Resolvent's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a continuous spectral transport geodesic connecting source and target poles with a
stepped-back conjugate phase mirror and a moving midpoint bead. Run after changing: brand/build.py
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap


def mark(pen: brand.Pen) -> str:
    """Two poles connected by a sweeping Optimal Transport geodesic and its conjugate mirror."""
    # Stepped-back conjugate mirror arc (Giant-FFT Palindrome / phase symmetry)
    mirror = pen.stroke("M 42 106 C 120 106, 214 228, 292 228", 24.0, faded=True)
    # Primary Optimal Transport geodesic curve rising cleanly from A to B
    geodesic = pen.stroke("M 42 246 C 122 246, 212 88, 292 88", 30.0, faded=False)
    # Source A, Target B, and transported midpoint nodes
    pole_a = pen.dot(42.0, 246.0, 26.0, faded=True)
    pole_b = pen.dot(292.0, 88.0, 26.0, faded=False)
    bead = pen.ring(167.0, 167.0, 34.0, 22.0, faded=False)
    return mirror + geodesic + pole_a + pole_b + bead


if __name__ == "__main__":
    brand.build(ROOT / "brand", "continuum", "resolvent", mark, "Continuum")
    print("Resolvent logos and icons written")
