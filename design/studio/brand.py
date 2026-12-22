"""A product's identity, drawn the same way for each product with a `brand/build.py` (Subprint and HBA-2X9 have none).

A product's `brand/build.py` draws only its mark (strokes and dots in a 334-unit square, in one colour with
an optional stepped-back part) and calls `build(...)`. This module does the rest exactly as the editor
shows it: the logotype is the mark beside the name set in Inter Medium in the studio kit's top-bar
proportions (the mark 20 px across, the name 15.5 px, 8 px between them, the name's line box centred on the
mark), all in the editor's ink on near-black. It writes the logos for dark and light backgrounds and in one
colour (stroked, as outlines and as PNG), the app icon (the mark on the kit's tile) as SVG, PNG and .icns.

Needs `resvg` (brew install resvg) and macOS `iconutil`; Python dependencies are declared by the caller's
uv script header: fonttools, uharfbuzz, picosvg.
"""

from __future__ import annotations

import shutil
import subprocess
import tempfile
from collections.abc import Callable
from dataclasses import dataclass
from pathlib import Path

import uharfbuzz as hb
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from picosvg.svg import SVG

REPO = Path(__file__).resolve().parents[2]
FONTS = REPO / "modules" / "visage-ui" / "fonts"
RESVG = shutil.which("resvg") or "/opt/homebrew/bin/resvg"

# The studio kit's theme (modules/visage-ui/include/hba/kit/context.h).
WINDOW = "#09090b"
RAISED = "#18181b"
EDGE = "#2a2a2e"
INK = "#f3f1ec"
SECOND = 0.55  # a mark's stepped-back part, as the editors draw it

MARK = 334.0  # a mark's square, in its own units

# Each scheme: the colour, and the stepped-back part's opacity.
SCHEMES = {
    "on-dark": (INK, SECOND),
    "on-light": (WINDOW, SECOND),
    "mono-white": ("#ffffff", 1.0),
    "mono-black": ("#000000", 1.0),
}

# The top bar's proportions, in mark units: the mark's square is 20 px there.
NAME_SIZE = 15.5 / 20.0 * MARK
NAME_GAP = 8.0 / 20.0 * MARK


@dataclass
class Pen:
    """What a mark draws with: its colour and the stepped-back opacity for one scheme."""

    colour: str
    second: float

    def stroke(self, d: str, width: float, faded: bool = False) -> str:
        fade = f' stroke-opacity="{self.second:g}"' if faded and self.second < 1.0 else ""
        return (
            f'<path d="{d}" fill="none" stroke="{self.colour}"{fade} stroke-width="{width:g}" '
            f'stroke-linecap="round" stroke-linejoin="round"/>'
        )

    def ring(self, cx: float, cy: float, r: float, width: float, faded: bool = False) -> str:
        fade = f' stroke-opacity="{self.second:g}"' if faded and self.second < 1.0 else ""
        return (
            f'<circle cx="{cx:g}" cy="{cy:g}" r="{r:g}" fill="none" stroke="{self.colour}"{fade} '
            f'stroke-width="{width:g}"/>'
        )

    def dot(self, cx: float, cy: float, r: float, faded: bool = False) -> str:
        fade = f' fill-opacity="{self.second:g}"' if faded and self.second < 1.0 else ""
        return f'<circle cx="{cx:g}" cy="{cy:g}" r="{r:g}" fill="{self.colour}"{fade}/>'


# A mark: given a pen, the SVG body inside the 334-unit square (ink touching its edges).
Mark = Callable[[Pen], str]


def outline(text: str, weight: str = "Medium", size: float = 100.0) -> tuple[str, float]:
    """Text as an SVG path with its baseline at y = 0, and its advance width."""
    path = str(FONTS / f"Inter-{weight}.ttf")
    face = hb.Face(hb.Blob.from_file_path(path))
    font = hb.Font(face)
    buffer = hb.Buffer()
    buffer.add_str(text)
    buffer.guess_segment_properties()
    hb.shape(font, buffer, {"kern": True, "liga": True})
    ttfont = TTFont(path)
    glyphs = ttfont.getGlyphSet()
    scale = size / face.upem
    x = 0.0
    commands: list[str] = []
    for info, position in zip(buffer.glyph_infos, buffer.glyph_positions, strict=True):
        pen = SVGPathPen(glyphs)
        transform = (scale, 0, 0, -scale, (x + position.x_offset) * scale, 0)
        glyphs[ttfont.getGlyphName(info.codepoint)].draw(TransformPen(pen, transform))
        commands.append(str(pen.getCommands()))
        x += position.x_advance
    return " ".join(commands), float(x * scale)


def svg(width: float, height: float, body: str, defs: str = "") -> str:
    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width:g}" height="{height:g}" '
        f'viewBox="0 0 {width:g} {height:g}">{"<defs>" + defs + "</defs>" if defs else ""}{body}</svg>\n'
    )


def logotype_body(mark: Mark, name: str, scheme: str) -> tuple[str, float]:
    """The mark and the name beside it, as the top bar draws them; returns the body and its width."""
    colour, second = SCHEMES[scheme]
    font = TTFont(str(FONTS / "Inter-Medium.ttf"))
    upem = font["head"].unitsPerEm
    ascender = font["hhea"].ascent / upem * NAME_SIZE
    descender = -font["hhea"].descent / upem * NAME_SIZE
    baseline = MARK / 2 + (ascender - descender) / 2  # the line box centred on the mark
    x = MARK + NAME_GAP
    path, width = outline(name, "Medium", NAME_SIZE)
    body = (
        mark(Pen(colour, second)) + f'<path transform="translate({x:.2f},{baseline:.2f})" d="{path}" fill="{colour}"/>'
    )
    return body, x + width


def tile(mark: Mark, size: float, x: float = 0.0, y: float = 0.0) -> str:
    """The kit's rounded tile with the mark on it, `size` across (the macOS icon corner)."""
    radius = size * 0.2237
    edge = max(size / 256, 0.75)
    inner = size * 0.6
    scale = inner / MARK
    offset = (size - inner) / 2
    return (
        f'<rect x="{x}" y="{y}" width="{size}" height="{size}" rx="{radius}" fill="url(#tile)"/>'
        f'<rect x="{x + edge / 2}" y="{y + edge / 2}" width="{size - edge}" height="{size - edge}" '
        f'rx="{radius - edge / 2}" fill="none" stroke="{EDGE}" stroke-width="{edge}"/>'
        f'<g transform="translate({x + offset:.3f},{y + offset:.3f}) scale({scale:.5f})">{mark(Pen(*SCHEMES["on-dark"]))}</g>'
    )


TILE_GRADIENT = (
    f'<linearGradient id="tile" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="{RAISED}"/>'
    f'<stop offset="1" stop-color="{WINDOW}"/></linearGradient>'
)


def write(path: Path, text: str) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return path


def rasterise(source: Path, target: Path, width: int) -> None:
    target.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([RESVG, str(source), str(target), "--width", str(width)], check=True)


def build(brand: Path, slug: str, name: str, mark: Mark, icns_name: str) -> None:
    """Writes every logo and icon for a product into its `brand/` folder."""
    logo = brand / "logo"
    for scheme in SCHEMES:
        colour, second = SCHEMES[scheme]
        body, width = logotype_body(mark, name, scheme)
        for stem, text, pixels in (
            (f"{slug}-logotype-{scheme}", svg(width, MARK, body), 2400),
            (f"{slug}-mark-{scheme}", svg(MARK, MARK, mark(Pen(colour, second))), 1024),
        ):
            source = write(logo / f"{stem}.svg", text)
            write(logo / "outlined" / f"{stem}.svg", SVG.parse(source).topicosvg().tostring(pretty_print=True) + "\n")
            rasterise(source, logo / "png" / f"{stem}.png", pixels)

    icon = brand / "icon"
    app = write(icon / f"{slug}-icon.svg", svg(1024, 1024, tile(mark, 824, 100, 100), TILE_GRADIENT))
    square = write(icon / f"{slug}-tile.svg", svg(512, 512, tile(mark, 512), TILE_GRADIENT))
    for size in (16, 32, 64, 128, 256, 512, 1024):
        rasterise(app, icon / "png" / f"icon-{size}.png", size)
    rasterise(square, icon / "png" / "tile-512.png", 512)
    if shutil.which("iconutil"):
        with tempfile.TemporaryDirectory() as scratch:
            iconset = Path(scratch) / f"{icns_name}.iconset"
            iconset.mkdir()
            for points in (16, 32, 128, 256, 512):
                rasterise(app, iconset / f"icon_{points}x{points}.png", points)
                rasterise(app, iconset / f"icon_{points}x{points}@2x.png", points * 2)
            subprocess.run(["iconutil", "-c", "icns", str(iconset), "-o", str(icon / f"{icns_name}.icns")], check=True)
