# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Render an eight-bar learning plate in Blender. Use one image of scratch space."""

import shutil
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

import bpy

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "blender"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from kinetics import FRAMES
from sculpture import build

HERE = Path(__file__).resolve().parent

base = HERE.parents[2] / "build/learn/track"
output = base / "blender"
output.mkdir(parents=True, exist_ok=True)
number, *still_frames = sys.argv[sys.argv.index("--") + 1 :]
pose = build(number, base)


def frame(f, path):
    pose(f)
    bpy.context.scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)


def movie(work):
    png = work / "image.png"
    video = work / "take.mp4"
    vf = "scale=in_range=full:out_range=tv:out_color_matrix=bt709,setparams=range=tv:colorspace=bt709:color_primaries=bt709:color_trc=bt709"
    cmd = [
        "ffmpeg",
        "-loglevel",
        "error",
        "-framerate",
        "30",
        "-f",
        "image2pipe",
        "-c:v",
        "png",
        "-i",
        "-",
        "-vf",
        vf,
        "-pix_fmt",
        "yuv420p",
        "-c:v",
        "libx264",
        "-crf",
        "12",
        "-threads",
        "3",
        "-preset",
        "fast",
        "-g",
        "42",
        "-movflags",
        "+faststart",
        str(video),
    ]
    with subprocess.Popen(cmd, stdin=subprocess.PIPE) as pipe:
        assert pipe.stdin is not None
        for f in range(FRAMES):
            frame(f, png)
            with png.open("rb") as data:
                shutil.copyfileobj(data, pipe.stdin)
    if pipe.returncode:
        raise RuntimeError(f"Encoder exited with code {pipe.returncode}")
    fields = "stream=width,height,color_space,color_transfer,color_primaries,r_frame_rate,nb_read_frames"
    probe = subprocess.check_output(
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
            fields,
            str(video),
        ],
        text=True,
    ).strip()
    if probe != f"1920,1080,bt709,bt709,bt709,30/1,{FRAMES}":
        raise RuntimeError(probe)
    video.replace(output / f"{number}.mp4")
    print("Ready", number, flush=True)


if still_frames:
    for f in still_frames:
        frame(int(f), output / f"{number}-{f}.png")
else:
    with TemporaryDirectory(dir=output) as temp:
        movie(Path(temp))
