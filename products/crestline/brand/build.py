#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Peak Mantle's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is the crestline itself: an un-dispersed peak rising past the horizon in faded ink, a
crisp horizontal ceiling horizon bar in full ink, and the chirp-dispersed, ceiling-tamed ridge
flowing cleanly beneath the horizon in full ink. The editor draws the same mark in code
(ui/src/mark.h), constant for constant.
Run it after changing the mark:
  products/crestline/brand/build.py
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 28.0
HORIZON_Y = 132.0


def mark(pen: brand.Pen) -> str:
    # Shaved raw peak cap above the ceiling horizon in faded ink (never crosses the bar)
    shaved_cap = pen.stroke(
        "M106,82 C132,36 202,36 228,82",
        STROKE * 0.86,
        faded=True,
    )
    # Crisp horizontal mastering ceiling horizon in full ink
    horizon = pen.stroke(
        f"M26,{HORIZON_Y:g} L308,{HORIZON_Y:g}",
        STROKE,
        faded=False,
    )
    # Broad dispersed crest ridge flowing cleanly beneath the horizon in full ink
    crest = pen.stroke(
        "M26,262 C88,262 108,186 167,186 C226,186 246,262 308,262",
        STROKE,
        faded=False,
    )
    return shaved_cap + horizon + crest


if __name__ == "__main__":
    brand.build(ROOT / "brand", "crestline", "peak mantle", mark, "Crestline")
    print("Peak Mantle logos and icons written")
