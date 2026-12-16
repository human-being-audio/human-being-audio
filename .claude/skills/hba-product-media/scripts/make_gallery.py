#!/usr/bin/env python3
# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy==2.5.5", "pillow==13.0.0"]
# ///
"""Cut the gallery shots and the catalogue card from the stills, encode them to WebP inside the site's budget,
and print the gallery entries for web/lib/media.ts (labels and alt text are yours to write).

Usage: make_gallery.py <gallery.json>          (see examples/*/gallery.json)

Item kinds:
  session - a composite still of Live's windows (f-*.png), cropped to the session box and scaled to 2560x1440
  full    - the whole plug-in editor (p-*.png minus its title bar), 1:1 Retina
  detail  - a 1:1 1920x1080 crop of the editor at "offset" (px from the content's top-left); marked detail: true;
            "cover" paints boxes (content px) over text the crop's edge would cut (video.json: takes.<n>.cover)
"at" picks the still by position in the take (0..1), so 0.6 is 60% of the way through.
"""

import json
import subprocess
import sys
from pathlib import Path

from PIL import Image

from media_common import TITLE_BAR_PX, close_filter, load_json, take, work_dir

BUDGET = 400 * 1024
REPO = Path(
    subprocess.run(
        ["git", "-C", str(Path(__file__).parent), "rev-parse", "--show-toplevel"],
        capture_output=True,
        text=True,
        check=True,
    ).stdout.strip()
)


def webp(png, dest):
    for q in (86, 80, 74, 68):
        subprocess.run(
            ["cwebp", "-quiet", "-q", str(q), "-m", "6", "-sharp_yuv", str(png), "-o", str(dest)], check=True
        )
        if dest.stat().st_size <= BUDGET:
            return q
    sys.exit(f"{dest} is still over {BUDGET // 1024} KB at q68")


def main():
    cfg = load_json(sys.argv[1])
    work = work_dir(cfg)
    slug = cfg["slug"]
    out = Path(cfg.get("out", REPO / "web/public/media" / slug)).expanduser()
    (out / "gallery").mkdir(parents=True, exist_ok=True)
    tmp = work / "gallery"
    tmp.mkdir(exist_ok=True)
    sx, sy, sw, sh = cfg.get("session", [370, 68, 4750, 2672])
    entries, thumbs = [], []
    for it in cfg["items"]:
        stills = work / "stills" / it["take"]

        def pick(pattern, stills=stills, item=it):
            files = sorted(stills.glob(pattern))
            if not files:
                sys.exit(f"no {pattern} stills in {stills}")
            return files[min(len(files) - 1, int(len(files) * item.get("at", 0.6)))]

        if it["kind"] == "session":
            im = Image.open(pick("f-*.png")).convert("RGB")
            for mx, my, mw, mh, col in it.get(
                "mask", cfg.get("mask", [])
            ):  # an item's own mask when its plug-in window sat elsewhere; the capture-indicator badge (see media_common.wide_filter)
                im.paste(tuple(int(col[i : i + 2], 16) for i in (2, 4, 6)), (mx, my, mx + mw, my + mh))
            im = im.crop((sx, sy, sx + sw, sy + sh)).resize((2560, 1440), Image.LANCZOS)
        elif it["kind"] == "full":
            src = Image.open(pick("p-*.png")).convert("RGB")
            im = src.crop(
                (0, TITLE_BAR_PX + cfg.get("trim", 0), src.width, src.height)
            )  # "trim": rows of the badge below the title bar
        elif it["kind"] == "detail":
            ox, oy = it["offset"]
            im = Image.open(pick("p-*.png")).convert("RGB")
            for mx, my, mw, mh, col in it.get("cover", []):  # content px, as media_common.detail_filter's cover
                box = (mx, TITLE_BAR_PX + my, mx + mw, TITLE_BAR_PX + my + mh)
                im.paste(tuple(int(col[i : i + 2], 16) for i in (2, 4, 6)), box)
            im = im.crop((ox, TITLE_BAR_PX + oy, ox + 1920, TITLE_BAR_PX + oy + 1080))
        else:
            sys.exit(f"unknown kind {it['kind']}")
        png = tmp / f"{it['file']}.png"
        im.save(png)
        dest = out / "gallery" / f"{it['file']}.webp"
        q = webp(png, dest)
        e = {"src": f"/media/{slug}/gallery/{it['file']}.webp"}
        if it["kind"] == "detail":
            e["detail"] = True
        e.update({"width": im.width, "height": im.height, "label": "", "alt": ""})
        entries.append(e)
        t = im.copy()
        t.thumbnail((640, 400))
        thumbs.append(t)
        print(f"{dest.name}: {im.width}x{im.height}, {dest.stat().st_size // 1024} KB (q{q})")

    sheet = Image.new("RGB", (640 * 4, 400 * ((len(thumbs) + 3) // 4)), (30, 30, 30))
    for k, t in enumerate(thumbs):
        sheet.paste(t, ((k % 4) * 640, (k // 4) * 400))
    sheet.save(work / "gallery-sheet.png")
    print("contact sheet:", work / "gallery-sheet.png")

    if "poster" in cfg:  # a caption-free close frame straight from a take
        p = cfg["poster"]
        tk = take(work, p["take"], cfg["pluginTitle"], cfg.get("takes", {}).get(p["take"]))
        t = tk["onset"] + (p.get("bar", 7.5) - 1) * 240.0 / cfg.get("bpm", 172) - tk["d"]
        png = tmp / "poster.png"
        subprocess.run(
            [
                "ffmpeg",
                "-hide_banner",
                "-loglevel",
                "error",
                "-y",
                "-ss",
                f"{t:.3f}",
                "-i",
                str(work / "takes" / f"{p['take']}.mov"),
                "-vf",
                close_filter(tk["rect"], cfg.get("bg", "0x0b0d12")),
                "-frames:v",
                "1",
                str(png),
            ],
            check=True,
        )
        dest = out / f"{slug}-card.webp"
        q = webp(png, dest)
        print(f"card: {dest} ({dest.stat().st_size // 1024} KB, q{q})")

    print("\ngallery entries for web/lib/media.ts (write each label and an alt that says what the shot shows):")
    print(json.dumps(entries, indent=2))


if __name__ == "__main__":
    main()
