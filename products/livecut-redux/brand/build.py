#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools==4.69.1", "uharfbuzz==0.57.0", "picosvg==0.23.0"]
# ///
"""Livecut Redux's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a roll: a slice replayed from its start, each repeat shorter than the last. The phrase is the
faded ring; inside it each repeat is a loop, and every loop passes through the same point on the right, where
the cut sends the playhead back to the slice's start. The loops close in on that point as the roll speeds up,
and the dot is the hit it lands on. Run it after changing the mark: brand/build.py
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402  # standalone uv script bootstrap

STROKE = 30.0
PHRASE = brand.MARK / 2 - STROKE / 2  # 152: the phrase's ink touches the square
REPEATS = (96.0, 58.0)                # each repeat a loop about 0.6 the size of the last
HIT = 24.0                            # the dot, at the centre of the shortest loop


def mark(pen: brand.Pen) -> str:
    c = brand.MARK / 2
    cut = c + PHRASE                  # x = 319: the point every loop passes through
    body = pen.ring(c, c, PHRASE, STROKE, faded=True)
    for r in REPEATS:
        body += pen.ring(cut - r, c, r, STROKE)
    return body + pen.dot(cut - REPEATS[-1], c, HIT)


if __name__ == "__main__":
    brand.build(ROOT / "brand", "livecut-redux", "livecut redux", mark, "LivecutRedux")
    print("Livecut Redux logos and icons written")
