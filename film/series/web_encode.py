"""Encode approved Product Sessions for the site's existing click-to-play video slots."""

import argparse
import hashlib
import json
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from sessions import DEST, scripts

BUILD = Path("build/site")
MEDIA = Path("../web/public/media")
FF = ["ffmpeg", "-nostdin", "-loglevel", "error", "-xerror", "-y", "-threads", "2"]


def check_size(kind, size):
    if size == 0:
        raise ValueError(f"{kind} is empty")
    if size > (400 * 1024 if kind == "webp" else 12 * 1024**2):
        raise ValueError(f"{kind} exceeds the site budget at {size} bytes")


def video_args(kind, slug, realtime_vp9=False):
    args = [
        "-threads",
        "4",
        "-g",
        "84",
        "-pix_fmt",
        "yuv420p",
        "-colorspace",
        "bt709",
        "-color_primaries",
        "bt709",
        "-color_trc",
        "bt709",
        "-color_range",
        "tv",
    ]
    if kind == "mp4":
        return [
            *args,
            "-c:v",
            "libx264",
            "-preset",
            "medium",
            "-profile:v",
            "high",
            "-level:v",
            "4.1",
            "-b:v",
            {"lineage": "1250k", "bench": "1380k"}.get(slug, "1410k"),
        ]
    return [
        *args,
        "-c:v",
        "libvpx-vp9",
        "-deadline",
        "realtime" if realtime_vp9 else "good",
        "-cpu-used",
        "5" if realtime_vp9 else "4",
        "-row-mt",
        "1",
        "-tile-columns",
        "2",
        "-b:v",
        "1490k",
    ]


def audio_args(kind, edit):
    if kind == "mp4":
        return ["-map", "0:a:0", "-c:a", "copy", "-movflags", "+faststart"]
    trim = ["-af", f"volume={edit['trimDb']}dB"] if "trimDb" in edit else []
    return ["-map", "1:a:0", *trim, "-c:a", "libopus", "-b:a", "192k", "-ar", "48000"]


def encode(root, slug, kind, realtime_vp9=False):
    print("Encoding", slug, kind, flush=True)
    edit = scripts()[slug]
    src = root / "Sessions" / f"{slug}.mp4"
    report = json.loads((root / "Checks" / f"{slug}.json").read_text())
    with src.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != report["sha256"]:
            raise ValueError(f"Check the approved master for {slug}")
    name = f"{slug}-demo-poster.webp" if kind == "webp" else f"{slug}-demo.{kind}"
    output = BUILD / name
    if kind == "webp":
        png = BUILD / f"{slug}.png"
        subprocess.run([*FF, "-ss", "3.7", "-i", src, "-frames:v", "1", png], check=True)
        command = ["cwebp", "-quiet", "-m", "5", "-q", "87", "-sharp_yuv", png, "-o", output]
    else:
        args = ["-map", "0:v:0", *video_args(kind, slug, realtime_vp9)]
        inputs = [*FF, "-i", src]
        if kind != "webm" or not realtime_vp9:
            args.extend(["-passlogfile", BUILD / name])
            subprocess.run([*inputs, *args, "-pass", "1", "-an", "-f", "null", "-"], check=True)
            args.extend(["-pass", "2"])
        if kind == "webm":
            inputs += ["-i", DEST / slug / "mix.wav"]
        command = [*inputs, *args, *audio_args(kind, edit), output]
    subprocess.run(command, check=True)
    check_size(kind, output.stat().st_size)
    output.replace(MEDIA / slug / name)
    print("Finished", slug, kind, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="Screening folder containing Sessions and Checks")
    parser.add_argument("slugs", nargs="+", choices=[*scripts(), "all"])
    parser.add_argument(
        "--formats", nargs="+", choices=["webp", "mp4", "webm"], default=["webp", "mp4", "webm"]
    )
    parser.add_argument("--realtime-vp9", action="store_true", help="Encode VP9 in a single real-time pass")
    parser.add_argument("--jobs", type=int, default=3)
    args = parser.parse_args()
    BUILD.mkdir(parents=True, exist_ok=True)
    names = scripts() if args.slugs == ["all"] else args.slugs
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        tasks = [
            pool.submit(encode, args.root, slug, kind, args.realtime_vp9)
            for kind in args.formats
            for slug in names
        ]
        for task in tasks:
            task.result()
