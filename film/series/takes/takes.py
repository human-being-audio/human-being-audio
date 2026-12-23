# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Prepare live captures and frame-synchronous native renders into three silent editor studies per product."""

import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.append(str(Path(__file__).resolve().parents[2]))

import restore

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
OUTPUT = ROOT / "film/public/sessions"
# The galleries the films were cut from: a later picture shows a later editor than the takes beside it.
GALLERIES = "54fb2d5731042e2969afd8ab921209cafee8b105"
FPS, BAR, BPM = 30, 42, 172
FRAMES = 8 * BAR
STRETCH = BAR * BPM / (240 * FPS)


def sessions():
    return json.loads((HERE / "cuts.json").read_text())


def git(*args):
    return subprocess.run(["git", "-C", ROOT, *args], check=True, capture_output=True).stdout


def still(slug, name):
    return git("show", f"{GALLERIES}:web/public/media/{slug}/gallery/{name}")


def start(shot):
    return shot["onset"] + (shot["bar"] - 1) * 240 / BPM


def check(info, expected):
    for key, value in expected.items():
        if info.get(key) != value:
            raise ValueError(f"{key}: expected {value}, saw {info.get(key)}")


def validate(path):
    (stream,) = json.loads(
        subprocess.check_output(
            [
                "ffprobe",
                "-v",
                "error",
                "-show_streams",
                "-of",
                "json",
                path,
            ]
        )
    )["streams"]
    if path.suffix == ".webp":
        check(stream, {"codec_name": "webp", "width": 1920, "height": 1080})
        return
    check(
        stream,
        {
            "codec_name": "h264",
            "width": 2560,
            "height": 1600,
            "nb_frames": str(FRAMES),
            "avg_frame_rate": f"{FPS}/1",
            "color_space": "bt709",
            "pix_fmt": "yuv420p",
        },
    )


def conform(work, output, edit, shot):
    src = restore.take(work, shot["file"])
    with src.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != shot["sha256"]:
            raise ValueError(f"{src}: verify the editor bounds and first downbeat before replacing this take")
    if edit.get("native"):
        validate(src)
        shutil.copyfile(src, output)
        return
    x, y = edit["xy"]
    # The title bar sits above the crop. Round window corners can still expose Live.
    filters = (
        f"crop=2560:1600:{x}:{y},setpts=PTS*{STRETCH},fps={FPS},"
        "drawbox=0:1562:38:38:0x0c0b0e:t=fill,drawbox=2522:1562:38:38:0x0c0b0e:t=fill,"
        "fillborders=left=4:right=4:top=4:bottom=4"
    )
    tmp = output.with_suffix(".partial.mp4")
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-xerror",
            "-y",
            "-ss",
            f"{start(shot):.6f}",
            "-hwaccel",
            "videotoolbox",
            "-i",
            src,
            "-an",
            "-map_metadata",
            "-1",
            "-filter_threads",
            "1",
            "-vf",
            filters,
            "-frames:v",
            str(FRAMES),
            "-c:v",
            "libx264",
            "-preset",
            "veryfast",
            "-crf",
            "11",
            "-g",
            str(BAR),
            "-threads",
            "3",
            "-pix_fmt",
            "yuv420p",
            "-colorspace",
            "bt709",
            "-color_primaries",
            "bt709",
            "-color_trc",
            "bt709",
            "-movflags",
            "+faststart",
            tmp,
        ],
        check=True,
    )
    validate(tmp)
    tmp.replace(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("slugs", nargs="*")
    parser.add_argument("--work", type=Path, default=Path.home() / ".cache/hba-media/work")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    cuts = sessions()
    with ThreadPoolExecutor(max_workers=3) as pool:
        for slug in args.slugs or cuts:
            edit = cuts[slug]
            dest = OUTPUT / slug
            jobs = []
            if not args.check:
                dest.mkdir(parents=True, exist_ok=True)
            if isinstance(edit["detail"], str):
                detail = dest / "detail.webp"
                if not args.check:
                    detail.write_bytes(still(slug, edit["detail"]))
                validate(detail)
            for index, shot in enumerate(edit["shots"], 1):
                path = dest / f"{index}.mp4"
                if args.check:
                    jobs.append(pool.submit(validate, path))
                else:
                    jobs.append(pool.submit(conform, args.work, path, edit, shot))
            for job in jobs:
                job.result()
            print(slug, flush=True)


if __name__ == "__main__":
    main()
