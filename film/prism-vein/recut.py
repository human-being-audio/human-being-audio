"""Render the two cuts from the local recording archive, into a fresh folder."""

import argparse
import json
import subprocess
from concurrent.futures import ProcessPoolExecutor
from itertools import pairwise
from pathlib import Path

from pictures import chapters, preview, render, shots
from prism_score import HERE, capture, mix


def metadata(folder):
    meta = ";FFMETADATA1\ntitle=Prism Vein in Ableton Live 12 | Play a drum break in chords\nartist=Human Being Audio\n"
    for (start, title), (end, _) in pairwise([*chapters, (480, "")]):
        meta += f"[CHAPTER]\nTIMEBASE=1/1000\nSTART={round(start * 1000)}\nEND={round(end * 1000)}\ntitle={title}\n"
    (folder / "chapters.txt").write_text(meta)
    header, *cues = (HERE / "English.vtt").read_text().strip().split("\n\n")
    assert header == "WEBVTT"
    subs = []
    for num, cue in enumerate(cues, 1):
        times, text = cue.split("\n", 1)
        subs.append(f"{num}\n{times.replace('.', ',')}\n{text}")
    (folder / "Prism Vein.srt").write_text("\n\n".join(subs) + "\n")


def encode(folder, title, audio):
    movie = folder / f"{title}.mp4"
    subprocess.run(
        [
            "ffmpeg",
            "-nostdin",
            "-v",
            "error",
            "-f",
            "concat",
            "-i",
            folder / "parts.txt",
            "-i",
            folder / audio,
            "-i",
            folder / "Prism Vein.srt",
            "-f",
            "ffmetadata",
            "-i",
            folder / "chapters.txt",
            "-map",
            "0:v",
            "-map",
            "1:a",
            "-map",
            "2:s",
            "-map_chapters",
            "3",
            "-map_metadata",
            "3",
            "-metadata:s:s:0",
            "language=eng",
            "-metadata:s:a:0",
            "language=eng",
            "-disposition:s:0",
            "0",
            "-c:v",
            "copy",
            "-c:a",
            "aac",
            "-b:a",
            "320k",
            "-c:s",
            "mov_text",
            "-movflags",
            "+faststart",
            movie,
        ],
        check=True,
    )
    info = json.loads(
        subprocess.check_output(["ffprobe", "-v", "error", "-show_chapters", "-show_streams", "-of", "json", movie])
    )
    video, sound, subs = info["streams"][:3]
    assert len(info["chapters"]) == len(chapters)
    assert video["nb_frames"] == "14400" and video["r_frame_rate"] == "30/1"
    assert (video["width"], video["height"]) == (1920, 1080)
    assert sound["channels"] == 2 and sound["sample_rate"] == "48000" and float(sound["duration"]) == 480
    assert subs["codec_name"] == "mov_text"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--preview", action="store_true", help="make a still from each shot and contact sheets")
    args = parser.parse_args()
    folder = args.output
    folder.mkdir(parents=True)
    x, offset = capture()
    if args.preview:
        preview(folder, offset)
        return
    metadata(folder)
    parts = list(pairwise([0, 10, 21, 31, 43, 54, 63, 73, len(shots)]))
    with ProcessPoolExecutor(max_workers=3) as pool:
        tasks = [pool.submit(render, folder, offset, a, b) for a, b in parts]
        mix(folder, x)
        for task in tasks:
            task.result()
    (folder / "parts.txt").write_text("".join(f"file 'part{a:02}.mp4'\n" for a, _ in parts))
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-ss",
            "2.6",
            "-i",
            folder / "part00.mp4",
            "-frames:v",
            "1",
            folder / "Prism Vein.png",
        ],
        check=True,
    )
    encode(folder, "Prism Vein", "Mix.wav")
    encode(folder, "Prism Vein - Music only", "Clean.wav")


if __name__ == "__main__":
    main()
