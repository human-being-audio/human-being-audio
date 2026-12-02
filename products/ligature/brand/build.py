#!/usr/bin/env -S uv run --quiet
# /// script
# requires-python = ">=3.11"
# dependencies = ["fonttools", "uharfbuzz", "picosvg"]
# ///
"""Ligature's identity: every logo and the app icon, drawn the studio's way (design/studio/brand.py).

The mark is a ligature: two keys, each a ring with its tonic at the centre, joined by the arc of the bridge between
them, with the pivot chord at its crown. Run it after changing the mark: brand/build.py
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT.parents[1] / "design" / "studio"))
import brand  # noqa: E402

# Drawn on a 512-unit square, then scaled to span 300 of the mark's 334 units and centred.
S = 300.0 / 360.0
CX, CY = 256.0, 253.0  # the middle of the drawing (the rings' outer edges, the pivot's top)
KEY_A = (126.0, 304.0)
KEY_B = (386.0, 304.0)
ARC = (KEY_A, (154.0, 136.0), (358.0, 136.0), KEY_B)
RING, RING_W, TONIC, PIVOT, ARC_W = 40.0, 24.0, 12.0, 25.0, 28.0


def at(x, y):
    return (x - CX) * S + brand.MARK / 2, (y - CY) * S + brand.MARK / 2


def split(points, t):
    """The cubic Bezier from t to 1 - t (De Casteljau), so the arc meets each key's ring instead of crossing it."""
    def at(p, u):
        (x0, y0), (x1, y1), (x2, y2), (x3, y3) = p
        a = ((1 - u) * x0 + u * x1, (1 - u) * y0 + u * y1)
        b = ((1 - u) * x1 + u * x2, (1 - u) * y1 + u * y2)
        c = ((1 - u) * x2 + u * x3, (1 - u) * y2 + u * y3)
        d = ((1 - u) * a[0] + u * b[0], (1 - u) * a[1] + u * b[1])
        e = ((1 - u) * b[0] + u * c[0], (1 - u) * b[1] + u * c[1])
        f = ((1 - u) * d[0] + u * e[0], (1 - u) * d[1] + u * e[1])
        return (f, e, c, p[3]), (p[0], a, d, f)
    tail, _ = at(points, t)
    _, head = at(tail, 1 - t / (1 - t))
    return head


def mark(pen: brand.Pen) -> str:
    (x0, y0), (x1, y1), (x2, y2), (x3, y3) = [at(x, y) for x, y in split(ARC, 0.13)]
    body = pen.stroke(f"M{x0:.2f},{y0:.2f} C{x1:.2f},{y1:.2f} {x2:.2f},{y2:.2f} {x3:.2f},{y3:.2f}", ARC_W * S)
    for key in (KEY_A, KEY_B):
        cx, cy = at(*key)
        body += pen.ring(cx, cy, RING * S, RING_W * S) + pen.dot(cx, cy, TONIC * S)
    return body + pen.dot(*at(256.0, 176.0), PIVOT * S)


if __name__ == "__main__":
    brand.build(ROOT / "brand", "ligature", "ligature", mark, "Ligature")
    print("Ligature logos and icons written")
