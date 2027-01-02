#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Apside logos and icons, drawn with the studio pen."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent


# 4D limit-cycle orbit kissing a curved Jawari bridge arch at the periapsis contact dot.
def mark(pen: brand.Pen) -> str:
    return (
        pen.stroke("M91,128 A76,46 0 1 1 243,128 A76,46 0 1 1 91,128", 22, faded=True)
        + pen.stroke("M45,134 A122,84 0 1 1 289,134 A122,84 0 1 1 45,134", 28)
        + pen.stroke("M34,274 Q167,196 300,274", 26)
        + pen.dot(167, 226, 24)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "apside", "apside", mark, "Apside")
    print("Apside logos and icons written")
