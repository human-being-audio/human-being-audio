#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Wakefield logos and icons, drawn with the studio pen."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "design" / "studio"))
import brand

ROOT = Path(__file__).resolve().parent.parent


# Supersonic Mach V-cone wake trailing a moving exciter dot over concentric wavefront arcs.
def mark(pen: brand.Pen) -> str:
    return (
        pen.stroke("M28,62 L274,167 L28,272", 30)
        + pen.stroke("M116,108 A86,86 0 0 1 116,226", 26, faded=True)
        + pen.stroke("M58,82 A148,148 0 0 1 58,252", 24, faded=True)
        + pen.dot(286, 167, 26)
    )


if __name__ == "__main__":
    brand.build(ROOT / "brand", "wakefield", "wakefield", mark, "Wakefield")
    print("Wakefield logos and icons written")
