"""Render full HD screening copies and verify the encoded files before placing them in Sessions."""

import argparse
import json
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from delivery import FF, OUTPUT, REMOTION, check  # noqa: E402  # direct script invocation from film/
from sessions import DEST, FRAMES, prepare, scripts, vtt  # noqa: E402  # direct script invocation from film/

PROFILE = (dict(OUTPUT[0], width=1920, height=1080, nb_frames=str(FRAMES)), OUTPUT[1])
BUILD = Path("build/episodes")


def audio_filter(episode):
    if "trimDb" not in episode:
        return []
    db = episode["trimDb"]
    if db >= 0:
        raise ValueError("The AAC trim should reduce peaks")
    return ["-af", f"volume={db}dB"]


def render(slug):
    with (BUILD / f"{slug}.log").open("w") as log:
        subprocess.run(
            [
                *REMOTION,
                "render",
                f"Session-{slug}",
                BUILD / f"{slug}.mp4",
                "--image-format=jpeg",
                "--jpeg-quality=96",
                "--color-space=bt709",
                "--crf=15",
                "--x264-preset=veryfast",
                "--muted",
                "--concurrency=6",
                "--gl=angle",
                "--is-production=false",
            ],
            stdout=log,
            stderr=subprocess.STDOUT,
            check=True,
        )


def deliver(root, slug):
    picture = BUILD / f"{slug}.mp4"
    tmp = BUILD / f"{slug}-mix.mp4"
    take = DEST / slug
    out = root / "Sessions"
    qc = root / "Checks"
    for folder in (out, qc):
        folder.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [
            *FF,
            "-i",
            picture,
            "-i",
            take / "mix.wav",
            "-map",
            "0:v",
            "-map",
            "1:a",
            "-c:v",
            "copy",
            *audio_filter(scripts()[slug]),
            "-c:a",
            "aac",
            "-b:a",
            "320k",
            "-ar",
            "48000",
            "-movflags",
            "+faststart",
            "-metadata",
            "title=" + scripts()[slug]["name"] + " | Human Being Audio",
            tmp,
        ],
        check=True,
    )
    report = check(tmp, PROFILE)
    report["file"] = slug + ".mp4"
    if abs(float(report["levels"]["input_i"]) + 15.5) > 1.1:
        raise ValueError("Check the measured loudness of " + slug)
    subprocess.run(
        [
            *FF,
            "-ss",
            "3.7",
            "-i",
            tmp,
            "-frames:v",
            "1",
            "-q:v",
            "2",
            out / (slug + ".jpg"),
        ],
        check=True,
    )
    subprocess.run(
        [
            *FF,
            "-i",
            tmp,
            "-vf",
            "select='eq(n,0)+eq(n,105)+eq(n,180)+eq(n,225)+eq(n,349)+eq(n,470)+eq(n,578)+eq(n,731)+eq(n,825)+eq(n,960)+eq(n,1035)+eq(n,1110)+eq(n,1220)+eq(n,1350)+eq(n,1455)+eq(n,1560)',scale=480:270,tile=4x4",
            "-frames:v",
            "1",
            "-q:v",
            "2",
            qc / (slug + ".jpg"),
        ],
        check=True,
    )
    text = json.loads((take / "measurements.json").read_text())["captions"]
    (out / (slug + ".vtt")).write_text(vtt(text))
    shutil.copyfile(take / "captions.srt", out / (slug + ".srt"))
    (qc / f"{slug}.json").write_text(json.dumps(report, indent=2) + "\n")
    shutil.move(tmp, out / (slug + ".mp4"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("slugs", nargs="+", choices=list(scripts()) + ["all"])
    parser.add_argument(
        "--mux-only",
        action="store_true",
        help="Use an already rendered picture and its prepared mix",
    )
    args = parser.parse_args()
    BUILD.mkdir(parents=True, exist_ok=True)
    for slug in scripts() if args.slugs == ["all"] else args.slugs:
        print("Rendering", slug, flush=True)
        if not args.mux_only:
            prepare(slug)
            render(slug)
        deliver(args.root, slug)


if __name__ == "__main__":
    main()
