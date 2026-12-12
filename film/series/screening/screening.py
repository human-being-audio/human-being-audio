# SPDX-License-Identifier: AGPL-3.0-or-later
"""Create the offline Product Sessions screening page without touching the new cuts."""

import argparse
import base64
import json
import shutil
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
FILM = ROOT / "film"


def asset(name):
    mime = "image/svg+xml" if name.endswith(".svg") else "font/woff2"
    raw = (FILM / "public" / name).read_bytes()
    return f"data:{mime};base64," + base64.b64encode(raw).decode()


def playlist(dest, preview):
    products = json.loads((ROOT / "studio.json").read_text())["products"]
    direction = json.loads((HERE.parent / "direction.json").read_text())
    chapters = {}
    for section in ("instruments", "effects"):
        for slug, items in json.loads(
            (HERE.parent / section / "chapters.json").read_text()
        ).items():
            if slug in chapters or len(items) != 4:
                raise ValueError(f"Supply one set of four chapters for {slug}")
            chapters[slug] = (section, items)
    if set(chapters) != set(direction) or set(direction) != {
        s for s, p in products.items() if not p.get("stage")
    }:
        raise ValueError("Match the screening playlist to all released products")
    result = []
    for slug, entry in direction.items():
        kind, items = chapters[slug]
        files = {
            ext: dest / "Sessions" / f"{slug}.{ext}"
            for ext in ("jpg", "mp4", "vtt", "srt")
        }
        missing = [
            f.name for f in files.values() if not f.is_file() or not f.stat().st_size
        ]
        if missing and not preview:
            raise ValueError(
                "Finish the pending media first or use --preview. Missing "
                + ", ".join(missing)
            )
        result.append(
            {
                "name": products[slug]["name"],
                "slug": slug,
                "role": entry["role"],
                "prompt": entry["say"],
                "tint": entry["tint"],
                "kind": kind,
                "chapters": items,
                "ready": not missing,
                "captions": "" if missing else files["vtt"].read_text(),
            }
        )
    return result


def build(dest, preview):
    items = playlist(dest, preview)
    current = dest / "Current"
    current.mkdir(parents=True, exist_ok=True)
    for item in items:
        slug = item["slug"]
        folder = ROOT / "web/public/media" / slug
        for ext, suffix in (("webp", "-demo-poster.webp"), ("mp4", "-demo.mp4")):
            src, dst = folder / (slug + suffix), current / f"{slug}.{ext}"
            if not dst.exists() or (src.stat().st_size, src.stat().st_mtime_ns) != (
                dst.stat().st_size,
                dst.stat().st_mtime_ns,
            ):
                shutil.copy2(src, dst)
    html = (HERE / "layout.html").read_text()
    for key, value in {
        "CSS": (HERE / "style.css").read_text(),
        "SCRIPT": (HERE / "screen.js").read_text(),
        "FACE": asset("anybody.woff2"),
        "MONO": asset("martian-mono.woff2"),
        "MARK": asset("mark.svg"),
        "FILMS": json.dumps(items, ensure_ascii=False).replace("<", r"\u003c"),
    }.items():
        html = html.replace("{{" + key + "}}", value)
    temp = dest / "index.html.partial"
    temp.write_text(html)
    temp.replace(dest / "index.html")
    return sum(item["ready"] for item in items), len(items)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument(
        "--preview",
        action="store_true",
        help="Keep current films available while drafts render",
    )
    args = parser.parse_args()
    count, total = build(args.destination, args.preview)
    print(f"{count}/{total} drafts ready at {args.destination / 'index.html'}")
