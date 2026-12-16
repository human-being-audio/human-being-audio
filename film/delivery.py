"""Render the Remotion picture once. Mux two masters and measure the delivered AAC."""

import argparse
import hashlib
import json
import shutil
import subprocess
from pathlib import Path

from finish import FRAMES, PUBLIC
from finish import main as premix

OUTPUT = (
    {
        "codec_name": "h264",
        "width": 2560,
        "height": 1440,
        "pix_fmt": "yuv420p",
        "field_order": "progressive",
        "color_range": "tv",
        "color_transfer": "bt709",
        "color_primaries": "bt709",
        "color_space": "bt709",
        "avg_frame_rate": "30/1",
        "nb_frames": str(FRAMES),
    },
    {"codec_name": "aac", "channels": 2, "sample_rate": "48000", "channel_layout": "stereo"},
)
FF = ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-xerror", "-y"]
REMOTION = ["node_modules/.bin/remotion"]
PICTURE = Path("build/picture.mp4")


def verify_streams(streams, profile=OUTPUT):
    if len(streams) != 2:
        raise ValueError("Deliver exactly one video and one audio stream")
    for actual, expected in zip(streams, profile, strict=True):
        for key, value in expected.items():
            if actual.get(key) != value:
                raise ValueError(f"{key}: got {actual.get(key)}, expected {value}")


def loudness(output):
    report, _ = json.JSONDecoder().raw_decode(output, output.rindex("{"))
    return report


def check(path, profile=OUTPUT):
    info = json.loads(
        subprocess.check_output(
            ["ffprobe", "-v", "error", "-print_format", "json", "-show_format", "-show_streams", path]
        )
    )
    verify_streams(info["streams"], profile)
    for stream in info["streams"]:
        if abs(float(stream["duration"]) - int(profile[0]["nb_frames"]) / 30) > 0.001:
            raise ValueError(f"Incorrect duration in {path}")
    with path.open("rb") as f:
        header = f.read(1024 * 1024)
    if not 0 < header.find(b"moov") < header.find(b"mdat"):
        raise ValueError("Move metadata before media for fast start")
    # Decode both streams fully, including AAC priming, and measure post-codec peak.
    command = [
        *FF,
        "-loglevel",
        "info",
        "-i",
        path,
        "-map",
        "0:v",
        "-map",
        "0:a",
        "-af",
        "loudnorm=I=-14:TP=-1:LRA=11:print_format=json",
        "-f",
        "null",
        "-",
    ]
    result = subprocess.run(command, check=False, stderr=subprocess.PIPE, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr[-2000:])
    levels = loudness(result.stderr)
    if float(levels["input_tp"]) > -1:
        raise ValueError("Lower pre-encode level to leave at least 1 dB true peak headroom")
    report = {
        "file": path.name,
        "bytes": path.stat().st_size,
        "faststart": True,
        "decoded": True,
        "levels": {k: v for k, v in levels.items() if k.startswith("input_")},
        "streams": info["streams"],
    }
    with path.open("rb") as f:
        report["sha256"] = hashlib.file_digest(f, "sha256").hexdigest()
    print(path, report["levels"], flush=True)
    return report


def render(out):
    premix()
    PICTURE.parent.mkdir(exist_ok=True)
    subprocess.run(
        [
            *REMOTION,
            "render",
            "SignalMatter",
            PICTURE,
            "--scale=1.3333333333333333",
            "--muted",
            "--image-format=png",
            "--crf=13",
            "--x264-preset=fast",
            "--color-space=bt709",
            "--concurrency=6",
        ],
        check=True,
    )
    subprocess.run(
        [
            *REMOTION,
            "still",
            "Cover",
            out / "Thumbnail.jpg",
            "--scale=1.3333333333333333",
            "--image-format=jpeg",
            "--jpeg-quality=96",
        ],
        check=True,
    )
    if (out / "Thumbnail.jpg").stat().st_size > 2000000:
        raise ValueError("Re-encode the cover below 2 MB")
    shutil.copyfile(PUBLIC / "captions.srt", out / "Signal Matter.srt")
    shutil.copyfile("YouTube.txt", out / "YouTube.txt")
    audio = out / "Audio"
    audio.mkdir(exist_ok=True)
    for f in ["voice.wav", "bed.wav", "mix.wav"]:
        shutil.copyfile(PUBLIC / f, audio / f)
    shutil.copyfile(PUBLIC / "sound/music.wav", audio / "music.wav")
    shutil.copytree(PUBLIC / "sound/stems", audio / "Stems", dirs_exist_ok=True)
    mux(out)


def mux(out):
    # Reserve extra headroom for AAC reconstruction of the break transients.
    audio = out / "Audio"
    for name, source in [("Signal Matter", "mix.wav"), ("Instrumental", "music.wav")]:
        subprocess.run(
            [
                *FF,
                "-i",
                PICTURE,
                "-i",
                audio / source,
                "-map",
                "0:v:0",
                "-map",
                "1:a:0",
                "-c:v",
                "copy",
                "-af",
                "volume=-1.3dB",
                "-c:a",
                "aac",
                "-ar",
                "48000",
                "-b:a",
                "320k",
                "-movflags",
                "+faststart",
                out / (name + ".mp4"),
            ],
            check=True,
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--check-only", action="store_true")
    args = parser.parse_args()
    dest = args.destination.expanduser().resolve()
    dest.mkdir(parents=True, exist_ok=True)
    if not args.check_only:
        render(dest)
    reports = [check(dest / name) for name in ["Signal Matter.mp4", "Instrumental.mp4"]]
    (dest / "QC.json").write_text(json.dumps(reports, indent=2) + "\n")
