# SPDX-License-Identifier: AGPL-3.0-or-later
"""Build the offline screening page against a fixed archive of comparison cuts."""

import argparse
import base64
import json
import shutil
from pathlib import Path
from tempfile import TemporaryDirectory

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
    # Afterbar has a separate 58-second edit, outside this series.
    released = {slug for slug, product in products.items() if not product.get("stage")}
    if set(chapters) != set(direction) or set(direction) != released - {"afterbar"}:
        raise ValueError("Match the screening playlist to the 40-bar Product Sessions")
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


def prepare_current(dest, items, originals):
    current = dest / "Current"
    if originals is None and not current.is_dir():
        raise ValueError(
            "For a new screening, supply --originals /path/to/archive/Current"
        )
    if originals is not None and current.exists():
        raise FileExistsError(
            f"{current} already exists. Omit --originals to refresh the page."
        )
    source = current if originals is None else originals
    files = [
        source / f"{item['slug']}.{ext}" for item in items for ext in ("mp4", "webp")
    ]
    missing = [p.name for p in files if not p.is_file() or not p.stat().st_size]
    if missing:
        raise ValueError(
            f"Restore the missing originals in {source}: " + ", ".join(missing)
        )
    if originals is None:
        return
    dest.mkdir(parents=True, exist_ok=True)
    # A failed copy must leave no partial archive for future refreshes.
    with TemporaryDirectory(dir=dest) as temp:
        for p in files:
            shutil.copy2(p, temp)
        Path(temp).rename(current)


def build(dest, preview, originals=None):
    items = playlist(dest, preview)
    prepare_current(dest, items, originals)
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
    parser.add_argument(
        "--originals",
        type=Path,
        help="Seed a new screening from the archived Current directory of MP4s and posters",
    )
    args = parser.parse_args()
    count, total = build(args.destination, args.preview, args.originals)
    print(f"{count}/{total} drafts ready at {args.destination / 'index.html'}")
