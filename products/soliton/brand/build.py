#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Three folded solitons, in the same positions as the editor mark."""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap


def mark(pen: brand.Pen) -> str:
    return (
        pen.stroke("M16,195 C124,195 80,16 167,16 S210,195 318,195", 32)
        + pen.stroke("M16,257 C102,257 108,318 167,318 S232,257 318,257", 32, faded=True)
        + pen.dot(167, 176, 31)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "soliton", "isotidal", mark, "Soliton")
    for svg in (ROOT / "brand" / "logo" / "outlined").glob("*.svg"):
        svg.write_text(svg.read_text().rstrip() + "\n")
    print("Isotidal logos and icons written")
