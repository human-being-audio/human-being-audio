#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Skewline logos and icons, drawn with the studio pen."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent


# Spectral arrival lines sheared across time above a zero-shift horizontal sub baseline.
def mark(pen: brand.Pen) -> str:
    return (
        pen.stroke("M19,295 L315,295", 34)
        + pen.stroke("M35,215 L155,215 L255,41 L305,41", 32)
        + pen.stroke("M35,128 L108,128 L182,41", 26, faded=True)
        + pen.stroke("M195,215 L299,128", 26, faded=True)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "skewline", "skewline", mark, "Skewline")
    print("Skewline logos and icons written")
