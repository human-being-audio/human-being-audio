"""Build the small chaptered screening copy and frame sheet from the final voiced MP4."""

import json
import subprocess
import sys
from pathlib import Path

from finish import FRAMES, RELEASED

FF = ["ffmpeg", "-nostdin", "-loglevel", "error", "-xerror", "-y"]


def chapter_map():
    edit = json.loads(Path("edit.json").read_text())
    starts = {0: edit["title"]}
    for index, shot in enumerate(edit["features"], 1):
        name = RELEASED[shot["slug"]]
        at = 168 * index
        if "dry" in shot:
            starts[at] = f"{name} — {shot['states'][0]}"
            starts[at + shot["dry"]] = f"{name} — {shot['states'][1]}"
        else:
            starts[at] = name
    starts.update(
        {1344: "Build", 1512: "Drop", 1680: "Seven stems", 1764: "The suite", 2016: "Human Being Audio"}
    )
    return starts


def metadata(starts):
    result = ";FFMETADATA1\n"
    for start, end in zip(starts, [*list(starts)[1:], FRAMES], strict=True):
        title = (
            starts[start].replace("\\", "\\\\").replace("#", "\\#").replace(";", "\\;").replace("=", "\\=")
        )
        result += f"[CHAPTER]\nTIMEBASE=1/30\nSTART={start}\nEND={end}\ntitle={title}\n"
    return result


def review(dest):
    folder = dest / "Review"
    folder.mkdir(exist_ok=True)
    original = dest / "Signal Matter.mp4"
    out = folder / "Screening.mp4"
    shots = chapter_map()
    subprocess.run(
        [
            *FF,
            "-i",
            original,
            "-f",
            "ffmetadata",
            "-i",
            "pipe:0",
            "-map",
            "0:v",
            "-map",
            "0:a",
            "-map_chapters",
            "1",
            "-vf",
            "scale=1280:720:flags=lanczos",
            "-c:v",
            "libx264",
            "-crf",
            "19",
            "-preset",
            "fast",
            "-g",
            "42",
            "-c:a",
            "copy",
            "-movflags",
            "+faststart",
            out,
        ],
        input=metadata(shots).encode(),
        check=True,
    )
    chapters = json.loads(
        subprocess.check_output(["ffprobe", "-v", "error", "-show_chapters", "-of", "json", out])
    )["chapters"]
    if [round(float(c["start_time"]) * 30) for c in chapters] != list(shots):
        raise ValueError("Chapter boundaries moved during encoding")
    frames = [
        0,
        80,
        221,
        301,
        369,
        471,
        565,
        642,
        714,
        799,
        897,
        971,
        1063,
        1111,
        1200,
        1254,
        1333,
        1431,
        1548,
        1643,
        1717,
        1886,
        1963,
        2114,
    ]
    selector = "+".join(f"eq(n\\,{f})" for f in frames)
    subprocess.run(
        [
            *FF,
            "-i",
            original,
            "-vf",
            f"select={selector},scale=560:315,tile=4x6:padding=4",
            "-frames:v",
            "1",
            folder / "Frames.png",
        ],
        check=True,
    )
    subprocess.run([*FF, "-i", out, "-f", "null", "-"], check=True)


if __name__ == "__main__":
    review(Path(sys.argv[1]))
