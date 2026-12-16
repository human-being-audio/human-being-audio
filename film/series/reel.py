"""Join the delivered episodes in direction.json order. Run from film after the episode mixes are final."""

import argparse
import hashlib
import json
import subprocess
import tempfile
from pathlib import Path

import soundfile as sf

from deliver_sessions import PROFILE
from delivery import FF, loudness, verify_streams
from finish import srt
from sessions import DEST, FRAMES, RATE, scripts

SECONDS = FRAMES // 30
SAMPLES = SECONDS * RATE


def metadata(names):
    template = "[CHAPTER]\nTIMEBASE=1/1000\nSTART={}\nEND={}\ntitle={}\n"
    return ";FFMETADATA1\n" + "".join(template.format(i * 56000, (i + 1) * 56000, name) for i, name in enumerate(names))


def captions(blocks):
    cues = []
    for i, items in enumerate(blocks):
        previous = 0
        for item in items:
            start, end = item["startMs"], item["endMs"]
            if not previous <= start < end <= SECONDS * 1000:
                raise ValueError(f"Check caption timing in episode {i + 1}")
            previous = end
            offset = i * SECONDS * 1000
            cues.append(dict(item, startMs=start + offset, endMs=end + offset))
    return srt(cues)


def audio_graph(items):
    clips = []
    for i, episode in enumerate(items):
        trim = f",volume={episode['trimDb']}dB" if "trimDb" in episode else ""
        clips.append(f"[{i + 2}:a]aformat=sample_fmts=fltp{trim}[a{i}]")
    labels = "".join(f"[a{i}]" for i in range(len(items)))
    return ";".join([*clips, f"{labels}concat=n={len(items)}:v=0:a=1,volume=-0.7dB[mix]"])


def probe(path):
    return json.loads(
        subprocess.check_output(
            [
                "ffprobe",
                "-v",
                "error",
                "-show_streams",
                "-show_chapters",
                "-show_data_hash",
                "sha256",
                "-of",
                "json",
                path,
            ]
        )
    )


def verify_chapters(chapters, names):
    if len(chapters) != len(names):
        raise ValueError("Missing chapters")
    for i, (chapter, name) in enumerate(zip(chapters, names, strict=True)):
        if (
            float(chapter["start_time"]) != i * SECONDS
            or float(chapter["end_time"]) != (i + 1) * SECONDS
            or chapter["tags"]["title"] != name
        ):
            raise ValueError(f"Incorrect chapter {i + 1} for {name}")


def verify_clock(track, pts, step, count):
    if len(pts) != count or sorted(pts) != list(range(0, count * step, step)):
        raise ValueError(f"Drift or missing timestamps in {track}")


def verify_packets(movie, count):
    packets = subprocess.check_output(
        [
            "ffprobe",
            "-v",
            "error",
            "-show_entries",
            "packet=stream_index,pts,duration,flags",
            "-of",
            "csv=p=0",
            movie,
        ],
        text=True,
    )
    video, audio, keys = [], [], set()
    for line in packets.splitlines():
        if not line:
            continue
        stream, t, duration, flags, *_ = line.split(",")
        pts = int(t)
        if stream == "0":
            if int(duration) != 3000:
                raise ValueError("Unexpected frame duration")
            video.append(pts)
            if "K" in flags:
                keys.add(pts)
        elif stream == "1":
            if int(duration) != 1024:
                raise ValueError("Unexpected AAC duration")
            audio.append(pts)
    verify_clock("video", video, 3000, count * FRAMES)
    if not audio or audio[0] != -1024:
        raise ValueError("Expected a single AAC priming packet")
    verify_clock("audio", audio[1:], 1024, count * SAMPLES // 1024)
    if not all(i * SECONDS * 90000 in keys for i in range(count)):
        raise ValueError("Each chapter needs a keyframe at the boundary")
    return {
        "videoFrames": len(video),
        "audioSamples": (len(audio) - 1) * 1024,
        "driftSamples": 0,
        "chapterKeyframes": count,
    }


def verify(movie, names):
    info = probe(movie)
    streams = [s for s in info["streams"] if s["codec_type"] in ("video", "audio")]
    verify_streams(streams, (dict(PROFILE[0], nb_frames=str(len(names) * FRAMES)), PROFILE[1]))
    for stream, scale in zip(streams, [90000, RATE], strict=True):
        if (
            stream["time_base"] != f"1/{scale}"
            or stream["start_pts"]
            or stream["duration_ts"] != len(names) * SECONDS * scale
        ):
            raise ValueError("The video and audio must cover the exact same interval")
    verify_chapters(info["chapters"], names)
    clock = verify_packets(movie, len(names))
    with movie.open("rb") as file:
        # The combined moov atom can span multiple megabytes.
        file.seek(int.from_bytes(file.read(4), "big") + 4)
        if file.read(4) != b"moov":
            raise ValueError("Expected faststart MP4")
    result = subprocess.run(
        [
            *FF,
            "-loglevel",
            "info",
            "-nostats",
            "-i",
            movie,
            "-map",
            "0:v",
            "-map",
            "0:a",
            "-af",
            "loudnorm=I=-15.5:TP=-1:LRA=11:print_format=json",
            "-f",
            "null",
            "-",
        ],
        text=True,
        stderr=subprocess.PIPE,
        check=True,
    )
    levels = {k: v for k, v in loudness(result.stderr).items() if k.startswith("input_")}
    print(movie.name, clock, levels, flush=True)
    if float(levels["input_tp"]) > -1 or abs(float(levels["input_i"]) + 15.5) > 1.1:
        raise ValueError(f"Check post-encode levels {levels}")
    with movie.open("rb") as file:
        digest = hashlib.file_digest(file, "sha256").hexdigest()
    return {
        "file": movie.name,
        "bytes": movie.stat().st_size,
        "sha256": digest,
        "faststart": True,
        "decoded": True,
        "levels": levels,
        "streams": streams,
        "chapters": info["chapters"],
        "clock": clock,
    }


def assemble(root, episodes):
    names = [episode["name"] for episode in episodes.values()]
    paths = []
    inputs = []
    blocks = []
    configs = set()
    for slug in episodes:
        path = root / "Sessions" / f"{slug}.mp4"
        streams = probe(path)["streams"]
        verify_streams(streams, PROFILE)
        video = streams[0]
        configs.add((int(video["id"], 0), video["time_base"], video["extradata_hash"]))
        if video["start_pts"] != 0 or float(video["duration"]) != SECONDS:
            raise ValueError(f"Check picture timing for {slug}")
        paths.append(path)
        mix = DEST / slug / "mix.wav"
        wav = sf.info(mix)
        if (wav.samplerate, wav.channels, wav.frames) != (RATE, 2, SAMPLES):
            raise ValueError(f"Reprint the mix for {slug}")
        inputs.extend(["-i", mix])
        cues = json.loads((mix.parent / "measurements.json").read_text())["captions"]
        if not cues or srt(cues) != (path.with_suffix(".srt")).read_text():
            raise ValueError(f"Refresh the captions for {slug}")
        blocks.append(cues)
    if len(configs) != 1:
        raise ValueError("Use the same H.264 configuration for all the episodes")
    track_id, _, _ = configs.pop()
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        work = Path(tmp)
        playlist = work / "video.ffconcat"
        # Only demux video. Including the old AAC priming packet would shift the picture by 1,024 samples.
        lines = ["ffconcat version 1.0", "stream", f"exact_stream_id {track_id}"]
        for path in paths:
            lines.extend([f"file '../Sessions/{path.name}'", f"duration {SECONDS}"])
        playlist.write_text("\n".join(lines) + "\n")
        chapters = work / "markers.ffmeta"
        chapters.write_text(metadata(names))
        movie = work / "Watch All.mp4"
        sidecar = movie.with_suffix(".srt")
        sidecar.write_text(captions(blocks))
        subprocess.run(
            [
                *FF,
                "-f",
                "concat",
                "-safe",
                "0",
                "-auto_convert",
                "0",
                "-i",
                playlist,
                "-f",
                "ffmetadata",
                "-i",
                chapters,
                *inputs,
                "-filter_complex",
                audio_graph(list(episodes.values())),
                "-map",
                "0:v:0",
                "-map",
                "[mix]",
                "-map_metadata",
                "1",
                "-map_chapters",
                "1",
                "-metadata",
                "title=Human Being Audio | Product Sessions",
                "-c:v",
                "copy",
                "-c:a",
                "aac",
                "-b:a",
                "320k",
                "-ar",
                "48000",
                "-movflags",
                "+faststart",
                movie,
            ],
            check=True,
        )
        report = verify(movie, names)
        report["sources"] = [{"slug": k, "trimDb": v.get("trimDb", 0)} for k, v in episodes.items()]
        report["captions"] = sum(map(len, blocks))
        checks = root / "Checks"
        checks.mkdir(exist_ok=True)
        (checks / "Watch All.json").write_text(json.dumps(report, indent=2) + "\n")
        sidecar.replace(root / sidecar.name)
        movie.replace(root / movie.name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    assemble(args.root.expanduser().resolve(), scripts())
