#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Timeslip logos and icons, drawn with the studio pen."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent


# Diagonal real-time freeze guide crossed by a curved time-slip trajectory with a live read-head dot.
def mark(pen: brand.Pen) -> str:
    return (
        pen.stroke("M32,58 L288,274", 22, faded=True)
        + pen.stroke("M32,58 C122,58 148,176 202,226 L202,118 C236,118 260,148 288,166", 30)
        + pen.dot(202, 118, 28)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "timeslip", "timeslip", mark, "Timeslip")
    print("Timeslip logos and icons written")
