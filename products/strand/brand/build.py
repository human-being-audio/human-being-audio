#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Three folded strands, in the same positions as the editor mark."""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap


def mark(pen: brand.Pen) -> str:
    return "".join(
        pen.stroke(
            f"M16,{182 + y} C92,{182 + y} 92,{16 + y} 167,{16 + y} S242,{182 + y} 318,{182 + y}",
            32,
            faded=y == 68,
        )
        for y in (0, 68, 136)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "strand", "shearline", mark, "Strand")
    print("Shearline logos and icons written")
