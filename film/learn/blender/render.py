# SPDX-License-Identifier: AGPL-3.0-or-later
"""Stream exactly 168 frames per plate through one temporary PNG."""

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import bpy

sys.path.insert(0, str(Path(__file__).parent))
from diagrams import create  # noqa: E402  # Blender -P omits script directory
from measure import FRAMES  # noqa: E402  # Blender -P omits script directory

BUILD = Path(__file__).resolve().parents[2] / "build/learn"
slug, letters, *preview = sys.argv[sys.argv.index("--") + 1 :]
dst = BUILD / "blender" / slug
dst.mkdir(parents=True, exist_ok=True)
play = create(slug, BUILD / "audio" / slug)


def render(letter, frame, png):
    play("abc".index(letter), frame)
    bpy.context.scene.render.filepath = str(png)
    bpy.ops.render.render(write_still=True)


def encode(letter):
    with tempfile.TemporaryDirectory(dir=dst) as work:
        png = Path(work) / "capture.png"
        video = Path(work) / "cut.mp4"
        cmd = [
            "ffmpeg",
            "-loglevel",
            "error",
            "-y",
            "-framerate",
            "30",
            "-f",
            "image2pipe",
            "-c:v",
            "png",
            "-i",
            "-",
            "-vf",
            "scale=in_range=full:out_range=tv:out_color_matrix=bt709,setparams=range=tv:colorspace=bt709:color_primaries=bt709:color_trc=bt709",
            "-pix_fmt",
            "yuv420p",
            "-c:v",
            "libx264",
            "-preset",
            "fast",
            "-threads",
            "3",
            "-crf",
            "12",
            "-g",
            "42",
            "-movflags",
            "+faststart",
            str(video),
        ]
        with subprocess.Popen(cmd, stdin=subprocess.PIPE) as pipe:
            for f in range(FRAMES):
                render(letter, f, png)
                with png.open("rb") as src:
                    shutil.copyfileobj(src, pipe.stdin)
        if pipe.returncode:
            raise RuntimeError(f"FFmpeg exited {pipe.returncode}")
        info = subprocess.check_output(
            [
                "ffprobe",
                "-v",
                "error",
                "-select_streams",
                "v",
                "-count_frames",
                "-of",
                "csv=p=0",
                "-show_entries",
                "stream=width,height,color_space,color_transfer,color_primaries,r_frame_rate,nb_read_frames",
                str(video),
            ],
            text=True,
        ).strip()
        if info != f"1920,1080,bt709,bt709,bt709,30/1,{FRAMES}":
            raise RuntimeError(f"Unexpected format {info}")
        video.replace(dst / f"{letter}.mp4")
        print(f"READY {slug} {letter}", flush=True)


for letter in letters:
    if preview:
        for n in preview:
            render(letter, int(n), dst / f"{letter}-{n}.png")
    else:
        encode(letter)
