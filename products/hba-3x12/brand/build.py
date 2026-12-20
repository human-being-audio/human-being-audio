#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Three folded strands, in the same positions as the editor mark."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent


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
    brand.build(ROOT / "brand", "hba-3x12", "hba-3x12", mark, "HBA3X12")
    print("HBA-3X12 logos and icons written")
