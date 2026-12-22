"""Conform original Live 12 screen recordings to the film and collect the full editors."""

import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.append(str(Path(__file__).resolve().parents[1]))

import restore

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUT = HERE.parent / "public/ui"
FPS, BAR, SOURCE_BPM = 30, 42, 172
STRETCH = BAR * SOURCE_BPM / (240 * FPS)


def features():
    return json.loads((HERE.parent / "edit.json").read_text())["features"]


def shots():
    return json.loads((HERE / "cuts.json").read_text())


def gallery():
    products = json.loads((ROOT / "studio.json").read_text())["products"]
    return [slug for slug, product in products.items() if not product.get("stage")]


def source_start(cue, dry):
    start = cue["onset"] + (cue["bar"] - 1) * 240 / SOURCE_BPM - dry / (FPS * STRETCH)
    if start < 0:
        raise ValueError("Record more pre-roll before this dry phrase")
    return start


def probe(path):
    result = subprocess.check_output(["ffprobe", "-v", "error", "-show_streams", "-of", "json", path])
    (stream,) = json.loads(result)["streams"]
    return stream


def is_full_editor(info):
    width, height = info["width"], info["height"]
    return (width, height) == (2980, 2050) or (width == 2560 and 1596 <= height <= 1600)


def still(slug):
    """The first full editor after the gallery's opening shot."""
    shots = sorted((ROOT / "web/public/media" / slug / "gallery").glob("*.webp"))
    for path in shots[1:]:
        if is_full_editor(probe(path)):
            return path
    raise ValueError(f"{slug}: add a full Retina editor to the gallery")


def validate(path):
    info = probe(path)
    if path.suffix == ".webp":
        if not is_full_editor(info):
            raise ValueError(f"{path}: select a full Retina editor from the gallery")
        return
    expected = dict(
        codec_name="h264",
        width=2560,
        height=1600,
        nb_frames=str(4 * BAR),
        avg_frame_rate=f"{FPS}/1",
        color_space="bt709",
        pix_fmt="yuv420p",
    )
    for key, value in expected.items():
        if info.get(key) != value:
            raise ValueError(f"{path}: expected {key}={value}, saw {info.get(key)}")


def sections(cue, dry):
    if "lastBar" in cue:
        return [(cue, dry, 3 * BAR), (cue["lastBar"], 0, BAR)]
    return [(cue, dry, 4 * BAR)]


def filters(cue):
    # The rounded window corners and capture badge are outside the editor artwork.
    return (
        f"crop=2560:1600:2480:1118,setpts=PTS*{STRETCH},fps={FPS},"
        f"trim=start_frame={cue.get('editorLagFrames', 0)},setpts=PTS-STARTPTS,"
        "drawbox=0:1562:38:38:0x0c0b0e:t=fill,drawbox=2522:1562:38:38:0x0c0b0e:t=fill,"
        "fillborders=left=4:right=4:top=4:bottom=4"
    )


def conform(work, slug, dry):
    inputs, graph = [], []
    plan = sections(shots()[slug], dry)
    for i, (cue, pre, frames) in enumerate(plan):
        src = restore.take(work, cue["file"])
        if hashlib.sha256(src.read_bytes()).hexdigest() != cue["sha256"]:
            raise ValueError(f"{src}: verify the crop and onset before updating cuts.json")
        inputs += ["-ss", f"{source_start(cue, pre):.6f}", "-threads", "2", "-i", src]
        graph.append(f"[{i}:v]{filters(cue)},trim=end_frame={frames}[v{i}]")
    streams = "".join(f"[v{i}]" for i in range(len(plan)))
    graph.append(f"{streams}concat=n={len(plan)}:v=1:a=0,fps={FPS}[out]")
    dest = OUT / f"{slug}.mp4"
    tmp = OUT / f"{slug}.partial.mp4"
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-xerror",
            "-y",
            *inputs,
            "-map_metadata",
            "-1",
            "-filter_complex_threads",
            "1",
            "-filter_complex",
            ";".join(graph),
            "-map",
            "[out]",
            "-frames:v",
            str(4 * BAR),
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
    tmp.replace(dest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, default=Path.home() / ".cache/hba-media/work")
    parser.add_argument("--check", action="store_true", help="Check the prepared files without raw takes")
    parser.add_argument("--stills-only", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    images = gallery()
    for slug in images:
        dest = OUT / f"{slug}.webp"
        if not args.check:
            shutil.copyfile(still(slug), dest)
        validate(dest)
    print(f"{len(images)} full editors", flush=True)
    if args.stills_only:
        return
    for feature in features():
        slug = feature["slug"]
        if slug not in images:
            raise ValueError(f"{slug}: choose a released product")
        if args.check:
            validate(OUT / f"{slug}.mp4")
        else:
            conform(args.work, slug, feature.get("dry", 0))
        print(slug, flush=True)


if __name__ == "__main__":
    main()
