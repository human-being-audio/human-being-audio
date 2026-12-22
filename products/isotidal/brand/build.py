#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Three folded solitons, in the same positions as the editor mark."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent


def mark(pen: brand.Pen) -> str:
    return (
        pen.stroke("M16,195 C124,195 80,16 167,16 S210,195 318,195", 32)
        + pen.stroke("M16,257 C102,257 108,318 167,318 S232,257 318,257", 32, faded=True)
        + pen.dot(167, 176, 31)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "isotidal", "isotidal", mark, "Isotidal")
    for svg in (ROOT / "brand" / "logo" / "outlined").glob("*.svg"):
        svg.write_text(svg.read_text().rstrip() + "\n")
    print("Isotidal logos and icons written")
