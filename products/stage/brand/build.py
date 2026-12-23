#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Stage logos and icons, drawn with the studio pen."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent


# A stage's frame, and one figure on it.
def mark(pen: brand.Pen) -> str:
    return pen.stroke("M167,315 L167,159", 38, faded=True) + pen.stroke("M35,315 L35,35 L299,35 L299,315", 38)


if __name__ == "__main__":
    brand.build(ROOT / "brand", "stage", "stage", mark, "Stage")
    print("Stage logos and icons written")
