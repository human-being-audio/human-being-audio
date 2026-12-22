#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Drive Braid logos and icons, drawn with the studio pen."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent


# The three paths from left to right, with a separate rail crossing each other rail.
def mark(pen: brand.Pen) -> str:
    return (
        pen.stroke("M19,19 L83,19 L251,315 L315,315", 38)
        + pen.stroke("M19,315 L83,315 L251,19 L315,19", 38, faded=True)
        + pen.stroke("M19,167 L315,167", 38)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "drive-braid", "drive braid", mark, "DriveBraid")
    print("Drive Braid logos and icons written")
